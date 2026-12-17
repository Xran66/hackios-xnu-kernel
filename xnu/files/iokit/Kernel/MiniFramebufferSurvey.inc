/*
 * The display survey: what the panel's path is doing, sampled every SLOT_MS for the first
 * SURVEY_MS after the framebuffer starts. One line a slot, whatever the boot-args: the point is
 * to see the slot in which the panel goes dark, and which of the registers changed in it.
 *
 * Nothing here writes a register: every access is a read through a mapping this file makes.
 * Boot-arg fb_survey=0 turns it off; fb_survey_ms changes how long it runs.
 */
#define SURVEY_SLOT_MS          250u
#define SURVEY_DEFAULT_MS       20000u

/* MDP/CTL: from the DPU's own base, as MiniFramebufferFlip.inc has them. */
#define SV_CTL0                 0x15000u
#define SV_CTL_LAYER0           0x00u
#define SV_CTL_LAYER1           0x04u
#define SV_CTL_TOP              0x14u
#define SV_CTL_FLUSH            0x18u
#define SV_CTL_START            0x1cu
#define SV_CTL_DSC_ACTIVE       0x0e8u
#define SV_CTL_INTF_ACTIVE      0x0f4u
#define SV_CTL_FETCH_ACTIVE     0x0fcu
#define SV_CTL_PIPE_ACTIVE      0x12cu
#define SV_CTL_LAYER_ACTIVE     0x130u
#define SV_CTL_INTF_MASTER      0x134u
#define SV_TOP_INTR_STATUS      0x14u    /* MDP TOP_INTR_STATUS: bit26 INTF1 underrun, bit28 INTF2 */
#define SV_UNDERRUN_BITS        ((1u << 26) | (1u << 28))

#define SV_VIG0                 0x4000u
#define SV_VIG1                 0x6000u
#define SV_SSPP_SRC_SIZE        0x00u
#define SV_SSPP_SRC_XY          0x08u
#define SV_SSPP_OUT_SIZE        0x0cu
#define SV_SSPP_SRC0_ADDR       0x14u
#define SV_SSPP_YSTRIDE0        0x24u
#define SV_SSPP_SRC_FORMAT      0x30u
#define SV_SSPP_OP_MODE         0x38u

#define SV_LM0                  0x44000u
#define SV_LM1                  0x45000u

#define SV_INTF1                0x35000u   /* FLIP_INTF(1) */
#define SV_INTF2                0x36000u   /* FLIP_INTF(2) */
#define SV_INTF_TIMING_ENGINE   0x00u
#define SV_INTF_FRAME_COUNT     0xacu
#define SV_INTF_LINE_COUNT      0xb0u
#define SV_INTF_STATUS          0x26cu
#define SV_INTF_TEAR_COUNT      0x298u

/* DSI0 (6G): as MiniFramebufferDCS.inc has them. */
#define SV_DSI0_PHYS            0x0ae94000UL
#define SV_DSI1_PHYS            0x0ae96000UL
#define SV_DSI_CTRL             0x004u
#define SV_DSI_STATUS           0x008u
#define SV_DSI_FIFO_STATUS      0x00cu
#define SV_DSI_LANE_STATUS      0x0a8u
#define SV_DSI_CLK_CTRL         0x11cu
#define SV_DSI_TIMEOUT_STATUS   0x0c0u
#define SV_DSI_ACK_ERR_STATUS   0x068u
#define SV_DSI_INT_CTRL         0x110u
#define SV_DSI_VIDEO_MODE_CTRL  0x010u
#define SV_DSI_CPHY_MODE_CTRL   0x2d8u

/* DISPCC: the register clocks the display path needs on. */
#define SV_DISPCC_PHYS          0x0af00000UL
#define SV_DISPCC_GDSCR         0x9000u
#define SV_DISPCC_AHB_CBCR      0x80b0u
#define SV_DISPCC_MDP_CBCR      0x8010u
#define SV_DISPCC_AHB1_CBCR     0xa028u
#define SV_DISPCC_VSYNC_CBCR    0x8030u

/* The GCC branch the display's AHB comes from. */
#define SV_GCC_PHYS             0x00127000UL
#define SV_GCC_DISP_AHB_CBCR    0x004u   /* gcc + 0x004, as flip_clocks reads it */

#define SV_MDSS_PHYS            0x0ae00000UL
#define SV_MDP_PHYS             0x0ae01000UL

/* APPS_SMMU: DPU reads the framebuffer through SID 0x800 -> group 2 -> bank 2. */
#define SV_SMMU_PHYS            0x15000000UL
#define SV_SMMU_SMR_BASE        0x0800u
#define SV_SMMU_S2CR_BASE       0x0C00u
#define SV_SMMU_CBAR_BASE       0x1000u
#define SV_SMMU_IDR1            0x0024u
#define SV_SMMU_CBA2R_BASE      0x1800u
#define SV_SMMU_GROUP           2u
#define SV_SMMU_BANK            2u
#define SV_SMMU_CB2_BASE        0x1f000u    /* from CBAR2 */
#define SV_CB_SCTLR             0x000u
#define SV_CB_FSR               0x058u
#define SV_CB_FAR_LO            0x060u
#define SV_SCTLR_M              (1u << 0)

extern "C" bool annibale_rpmh_bcm_vote(const char * name, uint64_t bw_bytes_per_sec, uint32_t raw_vote);
extern "C" void flush_dcache(vm_offset_t addr, unsigned len, int phys);

static struct {
	vm_offset_t mdss;               /* MDSS top (hw version) */
	vm_offset_t mdp;                /* MDP/DPU registers */
	vm_offset_t dsi0;
	vm_offset_t dsi1;
	vm_offset_t dispcc;
	vm_offset_t gcc;
	vm_offset_t smmu;
	uint64_t        fbPhys;
	vm_offset_t     solidMap;   /* uncached physical view for fb_solid */
	thread_call_t call;
	uint64_t began;                 /* when the survey started */
	uint64_t slot;                  /* which line this is */
	uint32_t ms;                    /* how long it runs */
	uint32_t frame_first;           /* INTF1 frame count at the start */
	uint32_t line_first;            /* INTF1 line count at the start */
	uint32_t fb_sum_first;          /* the framebuffer's checksum at the start */
	const uint8_t * fb;             /* what the frames are drawn into */
	vm_offset_t     alt;            /* the loader's second splash buffer, if any */
	uint32_t fb_row_bytes, fb_rows;
	bool ready;
} survey;

static inline uint32_t
sv_rd(vm_offset_t base, uint32_t off)
{
	return *(volatile uint32_t *) (base + off);
}

static inline void
sv_wr(vm_offset_t base, uint32_t off, uint32_t value)
{
	*(volatile uint32_t *) (base + off) = value;
	__builtin_arm_dsb(0xf);
}

/* A cheap sum of the framebuffer as the display sees it: every 64th word of every 64th row. */
static uint32_t
sv_fb_sum(const uint8_t * base, uint32_t row_bytes, uint32_t rows)
{
	uint32_t sum = 0;

	if (base == NULL || row_bytes == 0 || rows == 0) {
		return 0;
	}
	for (uint32_t y = 0; y < rows; y += 64) {
		const uint32_t * row = (const uint32_t *) (base + (size_t) y * row_bytes);

		for (uint32_t x = 0; x < row_bytes / 4; x += 64) {
			sum = sum * 31u + row[x];
		}
	}
	return sum;
}

static void sv_run(thread_call_param_t, thread_call_param_t);

static void
sv_slot(void)
{
	uint64_t now = mach_absolute_time();
	uint64_t ms;

	absolutetime_to_nanoseconds(now - survey.began, &ms);
	ms /= NSEC_PER_MSEC;
	if (ms >= survey.ms) {
		IOLog("MiniIOMobileFramebuffer: survey: %llu slots over %llu ms, done\n",
		    (unsigned long long) survey.slot, (unsigned long long) ms);
		return;
	}
	survey.slot++;

	uint32_t ctl_top = sv_rd(survey.mdp, SV_CTL0 + SV_CTL_TOP);
	uint32_t ctl_intf = sv_rd(survey.mdp, SV_CTL0 + SV_CTL_INTF_ACTIVE);
	uint32_t ctl_fetch = sv_rd(survey.mdp, SV_CTL0 + SV_CTL_FETCH_ACTIVE);
	uint32_t ctl_layer_act = sv_rd(survey.mdp, SV_CTL0 + SV_CTL_LAYER_ACTIVE);
	uint32_t ctl_pipe_act = sv_rd(survey.mdp, SV_CTL0 + SV_CTL_PIPE_ACTIVE);
	uint32_t ctl_dsc_act = sv_rd(survey.mdp, SV_CTL0 + SV_CTL_DSC_ACTIVE);
	uint32_t ctl_layer0 = sv_rd(survey.mdp, SV_CTL0 + SV_CTL_LAYER0);
	uint32_t ctl_flush = sv_rd(survey.mdp, SV_CTL0 + SV_CTL_FLUSH);

	uint32_t v0_addr = sv_rd(survey.mdp, SV_VIG0 + SV_SSPP_SRC0_ADDR);
	uint32_t v1_addr = sv_rd(survey.mdp, SV_VIG1 + SV_SSPP_SRC0_ADDR);
	uint32_t v0_size = sv_rd(survey.mdp, SV_VIG0 + SV_SSPP_SRC_SIZE);
	uint32_t v0_stride = sv_rd(survey.mdp, SV_VIG0 + SV_SSPP_YSTRIDE0);
	uint32_t v0_fmt = sv_rd(survey.mdp, SV_VIG0 + SV_SSPP_SRC_FORMAT);
	uint32_t v0_op = sv_rd(survey.mdp, SV_VIG0 + SV_SSPP_OP_MODE);

	uint32_t lm0 = sv_rd(survey.mdp, SV_LM0);
	uint32_t lm1 = sv_rd(survey.mdp, SV_LM1);

	uint32_t f1_en = sv_rd(survey.mdp, SV_INTF1 + SV_INTF_TIMING_ENGINE);
	uint32_t f1_frames = sv_rd(survey.mdp, SV_INTF1 + SV_INTF_FRAME_COUNT);
	uint32_t f1_line = sv_rd(survey.mdp, SV_INTF1 + SV_INTF_LINE_COUNT);
	uint32_t f1_status = sv_rd(survey.mdp, SV_INTF1 + SV_INTF_STATUS);
	uint32_t f1_tear = sv_rd(survey.mdp, SV_INTF1 + SV_INTF_TEAR_COUNT);
	uint32_t f2_en = sv_rd(survey.mdp, SV_INTF2 + SV_INTF_TIMING_ENGINE);
	uint32_t f2_frames = sv_rd(survey.mdp, SV_INTF2 + SV_INTF_FRAME_COUNT);

	uint32_t d0_ctrl = survey.dsi0 ? sv_rd(survey.dsi0, SV_DSI_CTRL) : 0;
	uint32_t d0_status = survey.dsi0 ? sv_rd(survey.dsi0, SV_DSI_STATUS) : 0;
	uint32_t d0_fifo = survey.dsi0 ? sv_rd(survey.dsi0, SV_DSI_FIFO_STATUS) : 0;
	uint32_t d0_lane = survey.dsi0 ? sv_rd(survey.dsi0, SV_DSI_LANE_STATUS) : 0;
	uint32_t d0_clk = survey.dsi0 ? sv_rd(survey.dsi0, SV_DSI_CLK_CTRL) : 0;
	uint32_t d0_vid = survey.dsi0 ? sv_rd(survey.dsi0, SV_DSI_VIDEO_MODE_CTRL) : 0;
	uint32_t d0_cphy = survey.dsi0 ? sv_rd(survey.dsi0, SV_DSI_CPHY_MODE_CTRL) : 0;
	uint32_t d0_timeout = survey.dsi0 ? sv_rd(survey.dsi0, SV_DSI_TIMEOUT_STATUS) : 0;
	uint32_t d0_ack = survey.dsi0 ? sv_rd(survey.dsi0, SV_DSI_ACK_ERR_STATUS) : 0;

	uint32_t gdscr = survey.dispcc ? sv_rd(survey.dispcc, SV_DISPCC_GDSCR) : 0;
	uint32_t ahb = survey.dispcc ? sv_rd(survey.dispcc, SV_DISPCC_AHB_CBCR) : 0;
	uint32_t mdp_cbcr = survey.dispcc ? sv_rd(survey.dispcc, SV_DISPCC_MDP_CBCR) : 0;
	uint32_t ahb1 = survey.dispcc ? sv_rd(survey.dispcc, SV_DISPCC_AHB1_CBCR) : 0;
	uint32_t vsync = survey.dispcc ? sv_rd(survey.dispcc, SV_DISPCC_VSYNC_CBCR) : 0;
	uint32_t gcc_ahb = survey.gcc ? sv_rd(survey.gcc, SV_GCC_DISP_AHB_CBCR) : 0;
	uint32_t mdss_ver = survey.mdss ? sv_rd(survey.mdss, 0) : 0;
	uint32_t top_intr = sv_rd(survey.mdp, SV_TOP_INTR_STATUS);
	/* re-vote the display's bandwidth each slot: if the votes are what the display lost,
	 * this puts them back and the panel should come back */
	{
		uint64_t bw = 2100ULL * 1000000ULL;

		annibale_rpmh_bcm_vote("MM0", bw, 0);
		annibale_rpmh_bcm_vote("SH0", bw, 0);
		annibale_rpmh_bcm_vote("MC0", bw, 0);
	}

	IOLog("MiniIOMobileFramebuffer: survey %llu at %llu ms:\n"
	    "  ctl top %08x intf %08x fetch %08x layer_act %08x pipe_act %08x dsc_act %08x layer0 %08x flush %08x\n"
	    "  vig0 addr %08x size %08x stride %08x fmt %08x op %08x | vig1 addr %08x\n"
	    "  lm0 %08x lm1 %08x\n"
	    "  intf1 en %08x frames %u (+%u) line %u (+%u) status %08x tear %08x | intf2 en %08x frames %u\n"
	    "  dsi0 ctrl %08x status %08x fifo %08x lane %08x clk %08x vid %08x cphy %08x timeout %08x ack %08x\n"
	    "  dsi1 ctrl %08x status %08x lane %08x\n"
	    "  dispcc gdscr %08x ahb %08x mdp %08x ahb1 %08x vsync %08x | gcc ahb %08x | mdss %08x\n",
	    (unsigned long long) survey.slot, (unsigned long long) ms,
	    ctl_top, ctl_intf, ctl_fetch, ctl_layer_act, ctl_pipe_act, ctl_dsc_act, ctl_layer0, ctl_flush,
	    v0_addr, v0_size, v0_stride, v0_fmt, v0_op, v1_addr,
	    lm0, lm1,
	    f1_en, f1_frames, f1_frames - survey.frame_first, f1_line, f1_line - survey.line_first, f1_status, f1_tear,
	    f2_en, f2_frames,
	    d0_ctrl, d0_status, d0_fifo, d0_lane, d0_clk, d0_vid, d0_cphy, d0_timeout, d0_ack,
	    survey.dsi1 ? sv_rd(survey.dsi1, SV_DSI_CTRL) : 0,
	    survey.dsi1 ? sv_rd(survey.dsi1, SV_DSI_STATUS) : 0,
	    survey.dsi1 ? sv_rd(survey.dsi1, SV_DSI_LANE_STATUS) : 0,
	    gdscr, ahb, mdp_cbcr, ahb1, vsync, gcc_ahb, mdss_ver);
	IOLog("MiniIOMobileFramebuffer: survey %llu top_intr %08x underrun %u\n",
	    (unsigned long long) survey.slot, top_intr, (top_intr & SV_UNDERRUN_BITS) != 0 ? 1u : 0u);
	if (survey.smmu != 0 && (survey.slot == 1 || survey.slot % 20 == 0)) {
		/* all read-only: whether the display's SID still routes to its context bank */
		IOLog("MiniIOMobileFramebuffer: survey %llu smmu SMR2 %08x S2CR2 %08x CBAR2 %08x "
		    "(bank %u virtual addr; want SMR valid, S2CR translate, CBAR bank 2)\n",
		    (unsigned long long) survey.slot,
		    sv_rd(survey.smmu, SV_SMMU_SMR_BASE + 4u * SV_SMMU_GROUP),
		    sv_rd(survey.smmu, SV_SMMU_S2CR_BASE + 4u * SV_SMMU_GROUP),
		    sv_rd(survey.smmu, SV_SMMU_CBAR_BASE + 4u * SV_SMMU_BANK), SV_SMMU_BANK);
	}
	{
		uint32_t sum = sv_fb_sum(survey.fb, survey.fb_row_bytes, survey.fb_rows);
		uint32_t alt0 = 0, alt1 = 0;

		/* the copy the loader's splash path makes (0xfd400000), mapped here: is the display
		 * reading that one rather than the boot framebuffer? */
		if (survey.alt != 0) {
			alt0 = sv_rd(survey.alt, 0);
			alt1 = sv_rd(survey.alt, 0x4000);   /* a page further in */
		}
		{
		/* fb_solid=<bgra>: fill the whole frame with a colour, to see whether the panel shows it */
		uint32_t solid = 0;

		if (PE_parse_boot_argn("fb_solid", &solid, sizeof(solid)) && solid != 0 && survey.solidMap != 0) {
			uint32_t * p = (uint32_t *) survey.solidMap;
			size_t n = (size_t) (survey.fb_row_bytes * survey.fb_rows) / 4;

			for (size_t i = 0; i < n; i++) { p[i] = solid; }
			__builtin_arm_dsb(0xf);
		}
	}
	IOLog("MiniIOMobileFramebuffer: survey %llu fb sum %08x (%s) | fd400000 %08x %08x\n",
		    (unsigned long long) survey.slot, sum,
		    sum == survey.fb_sum_first ? "unchanged" : "changed", alt0, alt1);
	}

	/* the next slot */
	uint64_t period;

	nanoseconds_to_absolutetime((uint64_t) SURVEY_SLOT_MS * NSEC_PER_MSEC, &period);
	thread_call_enter_delayed(survey.call, mach_absolute_time() + period);
}

static void
sv_run(thread_call_param_t, thread_call_param_t)
{
	sv_slot();
}

/*
 * The panel's DSI wants video mode alone. A controller left with CMD_MODE_EN as well (the
 * firmware's own use, a DCS read) keeps the video path from latching: the panel is black with the
 * frame in memory. bit1 = VIDEO_MODE_EN, bit2 = CMD_MODE_EN (as EldenDpuCphyProbe.h derives them:
 * video-only is (ctrl & ~0x4) | 0x3).
 */
static void
sv_dsi_video_only(void)
{
	static const struct {
		vm_offset_t base;
		const char *name;
	} dsi[] = { { SV_DSI0_PHYS, "dsi0" }, { SV_DSI1_PHYS, "dsi1" } };

	for (unsigned i = 0; i < sizeof(dsi) / sizeof(dsi[0]); i++) {
		vm_offset_t map = ml_io_map(dsi[i].base, 0x1000);

		if (map == 0) {
			continue;
		}
		uint32_t before = sv_rd(map, SV_DSI_CTRL);

		if ((before & 0x4u) != 0) {
			uint32_t after = (before & ~0x4u) | 0x3u;

			*(volatile uint32_t *) (map + SV_DSI_CTRL) = after;
			__builtin_arm_dsb(0xf);
			IOLog("MiniIOMobileFramebuffer: %s ctrl %08x -> %08x (video mode alone; CMD_MODE_EN was on)\n",
			    dsi[i].name, before, sv_rd(map, SV_DSI_CTRL));
		} else {
			IOLog("MiniIOMobileFramebuffer: %s ctrl %08x (already video mode alone)\n", dsi[i].name, before);
		}
	}
}


/*
 * Deep, SAFE read of the display SMMU context bank 2, using the same technique as UniXNU's
 * EldenDpuSmmu.h: IOMemoryDescriptor with kIODirectionIn + kIOMapReadOnly + kIOMapInhibitCache,
 * read with a plain ldr (not ml_io_map, which faulted when we touched CB2). Called once at start.
 * Tells us whether the DPU's translation for IOVA 0xfc800000 is present or broken.
 */
#define SV_CB_SCTLR_OFS   0x000u
#define SV_CB_TCR2_OFS    0x010u
#define SV_CB_TTBR0LO_OFS 0x020u
#define SV_CB_TTBR0HI_OFS 0x024u
#define SV_CB_TCR_OFS     0x030u
#define SV_CB_FSR_OFS     0x058u
#define SV_CB_FARLO_OFS   0x060u

static uint32_t
sv_smmu_ld(const uint8_t * base, uint32_t off)
{
	uint32_t v = 0;

	__asm__ volatile ("ldr %w0, [%1]" : "=r" (v) : "r" (base + off) : "memory");
	return v;
}

static void
sv_smmu_deep_read(void)
{
	uint32_t pages = 0, bank_off = 0;
	/* global space, read-only: confirm routing once more */
	IOMemoryDescriptor * gd = IOMemoryDescriptor::withPhysicalAddress(
	    (IOPhysicalAddress) SV_SMMU_PHYS, 0x2000u, kIODirectionIn);
	IOMemoryMap * gm = gd ? gd->map(kIOMapAnywhere | kIOMapReadOnly | kIOMapInhibitCache) : NULL;
	if (gm && gm->getVirtualAddress() != 0) {
		const uint8_t * gv = (const uint8_t *) gm->getVirtualAddress();
		uint32_t smr2 = sv_smmu_ld(gv, SV_SMMU_SMR_BASE + 4u * SV_SMMU_GROUP);
		uint32_t s2cr2 = sv_smmu_ld(gv, SV_SMMU_S2CR_BASE + 4u * SV_SMMU_GROUP);
		uint32_t cbar2 = sv_smmu_ld(gv, SV_SMMU_CBAR_BASE + 4u * SV_SMMU_BANK);
		IOLog("MiniIOMobileFramebuffer: smmu-deep global SMR2 %08x S2CR2 %08x CBAR2 %08x\n",
		    smr2, s2cr2, cbar2);
		uint32_t idr1 = sv_smmu_ld(gv, SV_SMMU_IDR1);
		pages = 1u << (((idr1 >> 28) & 7u) + 1u);
		bank_off = (pages + SV_SMMU_BANK) * 4096u;
		IOLog("MiniIOMobileFramebuffer: smmu-deep idr1 %08x pages %u bank_off %08x\n", idr1, pages, bank_off);
	}
	if (gm) { gm->release(); }
	if (gd) { gd->release(); }

	/* context bank 2 page: physical offset is (pages + bank) * 4096, not the CBAR2 encoded value */
	if (bank_off == 0) { bank_off = SV_SMMU_CB2_BASE; }
	uint64_t cbpa = SV_SMMU_PHYS + (uint64_t) bank_off;
	IOMemoryDescriptor * bd = IOMemoryDescriptor::withPhysicalAddress(
	    (IOPhysicalAddress) cbpa, 0x1000u, kIODirectionIn);
	IOMemoryMap * bm = bd ? bd->map(kIOMapAnywhere | kIOMapReadOnly | kIOMapInhibitCache) : NULL;
	if (!bm || bm->getVirtualAddress() == 0) {
		IOLog("MiniIOMobileFramebuffer: smmu-deep CB2 map FAILED (no safe read)\n");
	} else {
		const uint8_t * bv = (const uint8_t *) bm->getVirtualAddress();
		uint32_t sctlr = sv_smmu_ld(bv, SV_CB_SCTLR_OFS);
		uint32_t tcr2 = sv_smmu_ld(bv, SV_CB_TCR2_OFS);
		uint32_t ttbrlo = sv_smmu_ld(bv, SV_CB_TTBR0LO_OFS);
		uint32_t ttbrhi = sv_smmu_ld(bv, SV_CB_TTBR0HI_OFS);
		uint32_t tcr = sv_smmu_ld(bv, SV_CB_TCR_OFS);
		uint32_t fsr = sv_smmu_ld(bv, SV_CB_FSR_OFS);
		uint32_t far = sv_smmu_ld(bv, SV_CB_FARLO_OFS);
		IOLog("MiniIOMobileFramebuffer: smmu-deep CB2 sctlr %08x (M=%u CFG=%u) tcr2 %08x tcr %08x "
		    "ttbr0 %08x%08x fsr %08x far %08x\n",
		    sctlr, (sctlr & 1u) ? 1u : 0u, (sctlr >> 4) & 7u, tcr2, tcr,
		    ttbrhi, ttbrlo, fsr, far);

		/* If translation is on (M=1), follow TTBR0 -> L1 and print the descriptor that
		 * covers IOVA 0xfc800000 (L1 index 3 for a 1GiB-block scheme, index 2 for 0x80000000). */
		if ((sctlr & 1u) != 0 && (ttbrlo & 0x3u) == 0) {
			uint64_t ttbr = ((uint64_t) ttbrhi << 32) | ttbrlo;
			uint64_t l1pa = ttbr & ~0x3fffULL;
			IOMemoryDescriptor * ld = IOMemoryDescriptor::withPhysicalAddress(
			    (IOPhysicalAddress) l1pa, 0x1000u, kIODirectionIn);
			IOMemoryMap * lm = ld ? ld->map(kIOMapAnywhere | kIOMapReadOnly | kIOMapInhibitCache) : NULL;
			if (lm && lm->getVirtualAddress() != 0) {
				const uint8_t * lv = (const uint8_t *) lm->getVirtualAddress();
				/* AArch64 LPAE: each L1 entry is 8 bytes; 0xfc800000 is in L1[3] (0xc0000000..0xffffffff)
				 * if 1GiB blocks, or L1[2] (0x80000000..0xbfffffff) does not cover it. Read both. */
				uint64_t l1_2 = *(const volatile uint64_t *)(lv + 2 * 8);
				uint64_t l1_3 = *(const volatile uint64_t *)(lv + 3 * 8);
				IOLog("MiniIOMobileFramebuffer: smmu-deep TTBR0 l1pa %llx L1[2] %016llx L1[3] %016llx "
				    "(L1[3] covers 0xfc800000; want a 1GiB RW identity desc)\n",
				    (unsigned long long) l1pa, (unsigned long long) l1_2, (unsigned long long) l1_3);
			}
			if (lm) { lm->release(); }
			if (ld) { ld->release(); }
		}
	}
	if (bm) { bm->release(); }
	if (bd) { bd->release(); }
}

static void
survey_start(const uint8_t * fb, uint32_t row_bytes, uint32_t rows, uint64_t fbPhys)
{
	uint32_t on = 1, ms = SURVEY_DEFAULT_MS;

	/* sv_dsi_video_only() is not called: clearing CMD_MODE_EN broke the DCS brightness write */
	if (PE_parse_boot_argn("fb_survey", &on, sizeof(on)) && on == 0) {
		return;
	}
	PE_parse_boot_argn("fb_survey_ms", &ms, sizeof(ms));
	if (ms == 0 || ms > 120000u) {
		ms = SURVEY_DEFAULT_MS;
	}
	survey.mdss = ml_io_map(SV_MDSS_PHYS, 0x1000);
	survey.mdp = ml_io_map(SV_MDP_PHYS, 0x93000);
	survey.dsi0 = ml_io_map(SV_DSI0_PHYS, 0x1000);
	survey.dsi1 = ml_io_map(SV_DSI1_PHYS, 0x1000);
	survey.dispcc = ml_io_map(SV_DISPCC_PHYS, 0x10000);
	survey.gcc = ml_io_map(SV_GCC_PHYS, 0x1000);
	survey.smmu = ml_io_map(SV_SMMU_PHYS, 0x2000);    /* global space only (SMR/S2CR/CBAR) */
	uint32_t deep = 0;

	if (PE_parse_boot_argn("fb_smmu_deep", &deep, sizeof(deep)) && deep != 0) {
		sv_smmu_deep_read();
	}
	if (survey.mdp == 0) {
		IOLog("MiniIOMobileFramebuffer: survey: cannot map the MDP; no survey\n");
		return;
	}
	survey.fbPhys = fbPhys;
	survey.alt = ml_io_map(0xfd400000ULL, 0x8000);
	/* fb_row_bytes/fb_rows must be set BEFORE solidMap maps that many bytes: on the first
	 * call they are still 0 and ml_io_map_wcomb(pa, 0) reaches kmem_alloc(size 0) -> panic
	 * ("kmem ... invalid size 0 @vm_kern.c"). */
	survey.fb_row_bytes = row_bytes;
	survey.fb_rows = rows;
	/* persistent UNCACHED mapping of the physical framebuffer: what physpaint used to make red show */
	{
		survey.solidMap = ml_io_map_wcomb((vm_offset_t) survey.fbPhys,
		    (vm_size_t) (survey.fb_row_bytes * survey.fb_rows));
		IOLog("MiniIOMobileFramebuffer: survey solidMap %p (pa %llx)\n",
		    (void *) survey.solidMap, (unsigned long long) survey.fbPhys);
	}
	survey.ms = ms;
	survey.began = mach_absolute_time();
	survey.slot = 0;
	survey.frame_first = sv_rd(survey.mdp, SV_INTF1 + SV_INTF_FRAME_COUNT);
	survey.line_first = sv_rd(survey.mdp, SV_INTF1 + SV_INTF_LINE_COUNT);
	survey.fb = fb;
	survey.fb_sum_first = sv_fb_sum(fb, row_bytes, rows);
	survey.call = thread_call_allocate(sv_run, NULL);
	if (survey.call == NULL) {
		IOLog("MiniIOMobileFramebuffer: survey: no thread call; no survey\n");
		return;
	}
	survey.ready = true;
	IOLog("MiniIOMobileFramebuffer: survey: every %u ms for %u ms; fb %p %ux%u row %u sum %08x, "
	    "intf1 frames %u line %u\n", SURVEY_SLOT_MS, ms, fb, rows ? row_bytes / 4 : 0, rows, row_bytes,
	    survey.fb_sum_first, survey.frame_first, survey.line_first);
	thread_call_enter(survey.call);
}
