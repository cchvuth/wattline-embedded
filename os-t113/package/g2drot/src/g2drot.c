// SPDX-License-Identifier: GPL-2.0
/*
 * g2drot: the dash's flush through the G2D's rotation unit, the T113-S4's port of the F133's module (os-f133's
 * package/g2drot: the same unit at the same address, 0x05410000, the same CCU; registers from Allwinner's g2d_rcq:
 * RT-Thread's sunxi-hal g2d_top_type.h, g2d_rotate.c; the Dash's stock firmware turned its panel with the G2D too). The
 * dash draws a landscape canvas for a portrait panel: the unit turns each drawn area into the framebuffer while the
 * CPU draws the next one. Measured on the F133 (~6 ns a pixel with the cache work, against the CPU's 26-42); on the
 * T113 untested yet: what changed is the ARM side (caches_for, set_fb's page walk, the DMA device), not the unit's.
 *   open()       powers the unit: the CCU's bus, module (300 MHz) and MBUS gates, its reset (CCU 0x63C bit 16)
 *                released before any of its registers is touched (an unclocked block can hang the bus)
 *   mmap()       the caller's draw buffers: physically contiguous (CMA, lowmem), cached
 *   G2DROT_FB    the destination: the caller's mapping of the framebuffer, resolved to its (contiguous) pages;
 *                refused unless that mapping is uncached or write-combined (see caches_for)
 *   G2DROT_BLIT  one area: waits for the previous job, readies the caches, starts this one, returns
 *   G2DROT_WAIT  until the last job is done (the unit's done bit polled: no interrupt needed)
 * The unit (version 0x0110 on the F133): 90 and 270 degrees of 32-bit pixels, any width and height, any source pitch;
 * the destination's pitch must be a multiple of 8 bytes (an odd pixel count garbled its rows; never wrote outside
 * them; the T113's panel, 480 pixels wide: 1920 bytes).
 * One user at a time (root). A job that runs past 100 ms resets the unit and reports -ETIMEDOUT (the dash falls back
 * to its own rotation).
 * ponytail: the framebuffer's pages are taken as fixed (DRM's fbdev buffer lives as long as the system); a mode
 * change that reallocates it would need a reference held on it.
 */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/io.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/uaccess.h>
#include "g2drot.h"

#define CCU_BASE	0x02001000
#define CCU_G2D_BGR	0x63c	/* bit 0 bus gate (the clock framework's), bit 16 reset (1 = released) */
#define G2D_BASE	0x05410000
#define G2D_SIZE	0x30000
#define TOP_SCLK	0x00	/* bit 0 mixer, bit 1 rotate: module clock gates */
#define TOP_HCLK	0x04	/* their bus gates */
#define TOP_RST		0x08	/* their resets, 1 = released */
#define TOP_VER		0x10	/* bit 8: a rotate unit */
#define ROT		0x28000
#define ROT_CTL		(ROT + 0x00)	/* bit 0 enable, 4-5 quarter turns clockwise, 31 start */
#define ROT_INT		(ROT + 0x04)	/* bit 0 done (write 1 to clear), bit 16 its interrupt enable */
#define ROT_IFMT	(ROT + 0x20)	/* 0: ARGB8888 */
#define ROT_ISIZE	(ROT + 0x24)	/* (h-1) << 16 | (w-1) */
#define ROT_IPITCH0	(ROT + 0x30)
#define ROT_ILADD0	(ROT + 0x40)
#define ROT_IHADD0	(ROT + 0x44)
#define ROT_OSIZE	(ROT + 0x84)
#define ROT_OPITCH0	(ROT + 0x90)
#define ROT_OLADD0	(ROT + 0xa0)
#define ROT_OHADD0	(ROT + 0xa4)
#define BUF_MAX		(8 << 20)	/* the first frame drawn whole (the canvas: 1920 x 480 x 4 here, 3.7 MB) */

static void __iomem *ccu, *g2d;
static struct clk *c_bus, *c_mod, *c_mbus;
static struct platform_device *pdev;
static DEFINE_MUTEX(lock);
static bool opened, busy;
static struct page *buf;	/* the caller's draw buffers */
static size_t buf_len;
static dma_addr_t buf_dma;
static phys_addr_t fb_phys;	/* the framebuffer (0: not named yet) */
static u32 fb_len, fb_pitch, fb_w, fb_h;

/* the clocks on and the reset released (true), or all off again: its registers are touched only after true */
static bool clocks_on(void)
{
	if (clk_prepare_enable(c_bus))
		return false;
	writel(readl(ccu + CCU_G2D_BGR) | BIT(16), ccu + CCU_G2D_BGR);
	udelay(10);
	if (clk_prepare_enable(c_mod))
		goto bus;
	if (clk_prepare_enable(c_mbus))
		goto mod;
	if ((readl(ccu + CCU_G2D_BGR) & 0x10001) == 0x10001)
		return true;
	clk_disable_unprepare(c_mbus);
mod:
	clk_disable_unprepare(c_mod);
bus:
	writel(readl(ccu + CCU_G2D_BGR) & ~BIT(16), ccu + CCU_G2D_BGR);
	clk_disable_unprepare(c_bus);
	return false;
}

static void clocks_off(void)
{
	clk_disable_unprepare(c_mbus);
	clk_disable_unprepare(c_mod);
	writel(readl(ccu + CCU_G2D_BGR) & ~BIT(16), ccu + CCU_G2D_BGR);
	clk_disable_unprepare(c_bus);
}

static bool unit_on(void)
{
	if (!clocks_on())
		return false;
	writel(3, g2d + TOP_SCLK);
	writel(3, g2d + TOP_HCLK);
	writel(3, g2d + TOP_RST);
	return true;
}

static void unit_off(void)
{
	writel(0, g2d + ROT_INT);
	writel(0, g2d + TOP_RST);
	writel(0, g2d + TOP_HCLK);
	writel(0, g2d + TOP_SCLK);
	clocks_off();
}

/* the running job: done (0), or 100 ms gone (the unit reset, -ETIMEDOUT) */
static int job_wait(void)
{
	for (int i = 0; busy && i < 1500; i++) {
		if (readl(g2d + ROT_INT) & 1) {
			writel(BIT(16) | 1, g2d + ROT_INT);
			busy = false;
			return 0;
		}
		if (i < 20)
			udelay(5);	/* a strip's job is a few hundred us: look closely first */
		else
			usleep_range(50, 100);
	}
	if (!busy)
		return 0;
	pr_err("g2drot: job not done in 100 ms: rotate unit reset\n");
	writel(1, g2d + TOP_RST);
	writel(3, g2d + TOP_RST);
	busy = false;
	return -ETIMEDOUT;
}

/* The unit reads the source from memory and writes the framebuffer there, past the CPU's caches. The draw buffer is
 * cached (the CPU draws in it): its dirty lines are cleaned to memory first, else the unit reads stale pixels (the
 * F133's g2dtest saw every area come out stale with no clean). The DMA API does it here: clean by address to the point
 * of coherency (the A7's L1 and its L2, broadcast to the other core), the barrier after it. The framebuffer needs
 * nothing: DRM's fbdev buffer is dma_alloc_wc'd (sun4i sets no map_noncoherent) and mmap()ed by dma_mmap_wc, so the
 * caller's mapping is write-combined, the kernel's own remapped so too, and no line of it is ever dirty in a cache
 * (set_fb refuses any other mapping: on the F133 it was cached, and a dirty line evicted late put old pixels over the
 * unit's). The C906's ciall for big areas has no ARM match a module may use (set/way is not for SMP): the whole canvas
 * is cleaned line by line too (57,600 lines of 64 bytes; untested how long). */
static void caches_for(dma_addr_t src, size_t n)
{
	dma_sync_single_for_device(&pdev->dev, src, n, DMA_TO_DEVICE);
}

/* the pages looked up under mmap_lock alone, then lock taken to name them: mmap() is called with mmap_lock held and
 * takes lock, so lock is never held while waiting for mmap_lock */
static int set_fb(struct g2drot_fb *f)
{
	struct mm_struct *mm = current->mm;
	struct vm_area_struct *vma = NULL;
	unsigned long va, first = 0, a;
	pgprot_t p;
	int r = -EINVAL;

	if (!f->len || f->pitch % 8 || f->pitch < (u64)f->width * 4 || (u64)f->pitch * f->height > f->len ||
	    f->va > ULONG_MAX - f->len) {	/* (a 32-bit address space here) */
		pr_warn("g2drot: framebuffer refused: %u x %u, pitch %u, %u bytes\n", f->width, f->height, f->pitch, f->len);
		return -EINVAL;
	}
	va = f->va;
	mmap_read_lock(mm);
	vma = vma_lookup(mm, va);
	if (!vma || !(vma->vm_flags & (VM_IO | VM_PFNMAP)) || va + f->len > vma->vm_end)
		goto out;
	p = vma->vm_page_prot;	/* not cached: write-combined (dma_mmap_wc's) or strongly ordered */
	if (pgprot_val(p) != pgprot_val(pgprot_writecombine(p)) && pgprot_val(p) != pgprot_val(pgprot_noncached(p)))
		goto out;
	for (a = va & PAGE_MASK; a < va + f->len; a += PAGE_SIZE) {	/* every page: one contiguous run */
		struct follow_pfnmap_args pa = { .vma = vma, .address = a };
		unsigned long pfn;

		if (follow_pfnmap_start(&pa))
			goto out;
		pfn = pa.pfn;
		follow_pfnmap_end(&pa);	/* (the pfn kept past it: the ponytail above) */
		if (a == (va & PAGE_MASK))
			first = pfn;
		else if (pfn != first + ((a - (va & PAGE_MASK)) >> PAGE_SHIFT))
			goto out;
	}
	r = 0;
out:
	if (r)	/* (each refusal said: the dash's log only says it rotates on the CPU) */
		pr_warn("g2drot: framebuffer mapping refused (flags %lx, prot %08lx)\n", vma ? (unsigned long)vma->vm_flags : 0,
			vma ? (unsigned long)pgprot_val(vma->vm_page_prot) : 0);
	mmap_read_unlock(mm);
	if (r)
		return r;
	mutex_lock(&lock);
	fb_phys = PFN_PHYS(first) + (va & ~PAGE_MASK);
	fb_len = f->len, fb_pitch = f->pitch, fb_w = f->width, fb_h = f->height;
	mutex_unlock(&lock);
	return 0;
}

static int blit(struct g2drot_blit *b)
{
	u64 src_end = (u64)b->off + (u64)(b->h - 1) * b->pitch + (u64)b->w * 4, off;
	phys_addr_t dst;
	int deg, r;

	if (!fb_phys || !buf || b->w < 1 || b->h < 1 || b->w > 8192 || b->h > 8192 || b->off % 4 || b->pitch % 4 ||
	    b->pitch < b->w * 4 || src_end > buf_len || b->x < 0 || b->y < 0 || b->x + b->w > fb_h || b->y + b->h > fb_w)
		return -EINVAL;
	if (b->rot == 270) {	/* a quarter turn clockwise: canvas row y is panel column width-1-y */
		deg = 1;
		off = (u64)b->x * fb_pitch + (u64)(fb_w - b->y - b->h) * 4;
	} else if (b->rot == 90) {
		deg = 3;
		off = (u64)(fb_h - b->x - b->w) * fb_pitch + (u64)b->y * 4;
	} else {
		return -EINVAL;
	}
	if (off + (u64)(b->w - 1) * fb_pitch + (u64)b->h * 4 > fb_len)	/* its w rows of h pixels: in the framebuffer */
		return -EINVAL;
	dst = fb_phys + off;
	r = job_wait();
	if (r)
		return r;
	caches_for(buf_dma + b->off, src_end - b->off);
	writel(1 | deg << 4, g2d + ROT_CTL);
	writel(0, g2d + ROT_IFMT);
	writel((b->h - 1) << 16 | (b->w - 1), g2d + ROT_ISIZE);
	writel(b->pitch, g2d + ROT_IPITCH0);
	writel(lower_32_bits(buf_dma + b->off), g2d + ROT_ILADD0);
	writel(upper_32_bits(buf_dma + b->off) & 0xff, g2d + ROT_IHADD0);
	writel((b->w - 1) << 16 | (b->h - 1), g2d + ROT_OSIZE);
	writel(fb_pitch, g2d + ROT_OPITCH0);
	writel(lower_32_bits(dst), g2d + ROT_OLADD0);
	writel(upper_32_bits(dst) & 0xff, g2d + ROT_OHADD0);
	writel(BIT(16) | 1, g2d + ROT_INT);	/* (its interrupt line is not requested: the GIC keeps it masked) */
	writel(readl(g2d + ROT_CTL) | BIT(31), g2d + ROT_CTL);
	busy = true;
	return 0;
}

static long g2drot_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct g2drot_blit b;
	struct g2drot_fb f;
	long r;

	switch (cmd) {
	case G2DROT_FB:
		if (copy_from_user(&f, (void __user *)arg, sizeof(f)))
			return -EFAULT;
		return set_fb(&f);	/* takes lock itself, after mmap_lock is let go */
	case G2DROT_BLIT:
		if (copy_from_user(&b, (void __user *)arg, sizeof(b)))
			return -EFAULT;
		mutex_lock(&lock);
		r = blit(&b);
		mutex_unlock(&lock);
		if (r == -EINVAL)	/* (once a dash: it stops using the unit; S07g2drot reads it as the unit failed) */
			pr_warn("g2drot: area refused (%u x %u at %d,%d, rot %u)\n", b.w, b.h, b.x, b.y, b.rot);
		return r;
	case G2DROT_WAIT:
		mutex_lock(&lock);
		r = job_wait();
		mutex_unlock(&lock);
		return r;
	}
	return -ENOTTY;
}

static int g2drot_mmap(struct file *file, struct vm_area_struct *vma)
{
	size_t len = vma->vm_end - vma->vm_start;
	int r = -EBUSY;

	if (vma->vm_pgoff || !len || len > BUF_MAX)
		return -EINVAL;
	mutex_lock(&lock);
	if (buf)
		goto out;
	r = -ENOMEM;
	buf = dma_alloc_pages(&pdev->dev, len, &buf_dma, DMA_TO_DEVICE, GFP_KERNEL);
	if (!buf) {
		pr_warn("g2drot: no %zu bytes of CMA\n", len);
		goto out;
	}
	buf_len = len;
	r = dma_mmap_pages(&pdev->dev, vma, len, buf);	/* cached, as any memory the CPU draws in */
	if (r) {
		dma_free_pages(&pdev->dev, len, buf, buf_dma, DMA_TO_DEVICE);
		buf = NULL;
	}
out:
	mutex_unlock(&lock);
	return r;
}

static int g2drot_open(struct inode *inode, struct file *file)
{
	int r = 0;

	mutex_lock(&lock);
	if (opened) {
		r = -EBUSY;
	} else if (!unit_on()) {
		pr_warn("g2drot: clocks not on\n");
		r = -EIO;
	} else {
		opened = true;
	}
	mutex_unlock(&lock);
	return r;
}

static int g2drot_release(struct inode *inode, struct file *file)	/* after the last mapping is gone too */
{
	mutex_lock(&lock);
	job_wait();
	unit_off();
	if (buf)
		dma_free_pages(&pdev->dev, buf_len, buf, buf_dma, DMA_TO_DEVICE);
	buf = NULL, fb_phys = 0, opened = false;
	mutex_unlock(&lock);
	return 0;
}

static const struct file_operations g2drot_fops = {
	.owner = THIS_MODULE,
	.open = g2drot_open,
	.release = g2drot_release,
	.mmap = g2drot_mmap,
	.unlocked_ioctl = g2drot_ioctl,
};

static struct miscdevice g2drot_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "g2drot",
	.fops = &g2drot_fops,
	.mode = 0600,
};

static struct clk *ccu_clk(struct device_node *np, int idx)
{
	struct of_phandle_args a = { .np = np, .args_count = 1, .args = { idx } };

	return of_clk_get_from_provider(&a);
}

static void put_all(void)
{
	if (!IS_ERR_OR_NULL(pdev))
		platform_device_unregister(pdev);
	if (g2d)
		iounmap(g2d);
	if (ccu)
		iounmap(ccu);
	if (!IS_ERR_OR_NULL(c_bus))
		clk_put(c_bus);
	if (!IS_ERR_OR_NULL(c_mod))
		clk_put(c_mod);
	if (!IS_ERR_OR_NULL(c_mbus))
		clk_put(c_mbus);
}

static int __init g2drot_init(void)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, "allwinner,sun20i-d1-ccu");
	u32 ver;
	int r;

	if (!np)
		return -ENODEV;
	c_bus = ccu_clk(np, 32);	/* CLK_BUS_G2D */
	c_mod = ccu_clk(np, 31);	/* CLK_G2D */
	c_mbus = ccu_clk(np, 53);	/* CLK_MBUS_G2D */
	of_node_put(np);
	ccu = ioremap(CCU_BASE, 0x1000);
	g2d = ioremap(G2D_BASE, G2D_SIZE);
	pdev = platform_device_register_simple("g2drot", -1, NULL, 0);
	r = -ENODEV;
	if (IS_ERR(c_bus) || IS_ERR(c_mod) || IS_ERR(c_mbus) || !ccu || !g2d || IS_ERR(pdev))
		goto fail;
	dev_clear_dma_coherent(&pdev->dev);	/* ARM's default (no node says dma-coherent), said before the mask sets
						 * dma_skip_sync from it: caches_for's clean must not be skipped */
	r = dma_coerce_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(32));
	if (r)
		goto fail;
	clk_set_rate(c_mod, 300000000);	/* g2d has no CLK_SET_RATE_PARENT: no PLL retuned, only its divider and mux */
	r = -ENODEV;
	if (!clocks_on())	/* the version word, with the unit clocked and out of reset */
		goto fail;
	ver = readl(g2d + TOP_VER);
	clocks_off();
	if (!(ver >> 8 & 1)) {
		pr_err("g2drot: no rotate unit (version %08x)\n", ver);
		goto fail;
	}
	r = misc_register(&g2drot_misc);
	if (r)
		goto fail;
	pr_info("g2drot: G2D %04x, rotate unit at %08x\n", ver >> 16, G2D_BASE + ROT);
	return 0;
fail:
	put_all();
	return r;
}

static void __exit g2drot_exit(void)
{
	misc_deregister(&g2drot_misc);
	put_all();
}

module_init(g2drot_init);
module_exit(g2drot_exit);
MODULE_DESCRIPTION("G2D rotation for the dash's flush (Allwinner T113-S4)");
MODULE_LICENSE("GPL");
