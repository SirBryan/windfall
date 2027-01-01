// SPDX-License-Identifier: MIT
// Starts Navi 14's video block (VCN 2.0) and gives it work: navi_video.inc for the block before its rings became one. Part
// of gfx10.cpp.
//
// The sequence follows Linux amdgpu at v6.18 (MIT, Copyright Advanced Micro Devices, Inc.): vcn_v2_0.c with DPG (the block
// saves power by itself between frames), amdgpu_vcn.c and amdgpu_vcn.h. What the block uses is in VRAM, but for shared RAM
// (share()), and the CPU polls a fence: no interrupts or doorbells.
#define mmUVD_RBC_XX_IB_REG_CHECK 0x026b // vcn_v2_0.c has these two itself
#define mmUVD_RBC_XX_IB_REG_CHECK_BASE_IDX 1
#define mmUVD_REG_XX_MASK 0x026c
#define mmUVD_REG_XX_MASK_BASE_IDX 1
constexpr uint64_t kVideo = 184 * kMiB, kVideoBytes = 2 * kMiB; // not a client's: a killed process leaves the block running
constexpr uint64_t kVideoShare = 32 * kMiB;                     // where the block finds shared RAM, in VMID 0's page table
constexpr uint64_t kVideoRuns = kPspFence + 0x100;              // not 0 while it does; a new start of the card clears it
struct Vcn final : VideoBlock {
    // Offsets in its own memory
    static constexpr uint32_t kStackBytes = 128u << 10, kContext = 0, kContextBytes = 512u << 10;
    static constexpr uint32_t kShared = kContext + kContextBytes, kDecodeRing = kShared + 0x1000, kEncodeRing = kDecodeRing + 0x1000,
                              kIdleRing = kEncodeRing + 0x1000, kFence = kIdleRing + 0x1000, kIb = kFence + 0x1000, kIbBytes = 0x4000,
                              kImage = 1u << 20, kRingDwords = 1024;
    // amdgpu_fw_shared.multi_queue: a byte for the mode of each ring, decoding at 57, encoding at 58 and 59
    static constexpr uint32_t kQueues = kShared + 56, kDecodeReset = 1u << 8, kEncodeReset = 1u << 16 | 1u << 24; // FW_QUEUE_RING_RESET
    static_assert(kIb + kIbBytes <= kImage && kVideo + kVideoBytes <= kTmr && kVideoRuns < kFaultPage);
    // The registers that the decoding ring's packets write, by their addresses within the block
    enum : uint32_t { CONTEXT_ID = 0x1fd, DATA0 = 0x504, DATA1 = 0x505, CMD = 0x503, NOTHING = 0x53f, IB_VMID = 0x1e1, IB_LOW = 0x5a7, IB_HIGH = 0x5a6, IB_SIZE = 0x1e2 };
    enum : uint32_t { FENCE = 0, TRAP = 1, START = 0xa, END = 0xb }; // VCN_DEC_CMD_*

    Bus bus; // the caller's may go before this does
    Gpu g;
    static constexpr uint64_t mem = kVideo;
    uint32_t encoder = 0, decodeAt = 0, encodeAt = 0, fence = 0;
    bool powered = false, stuck = false, paused = false;
    std::vector<HostMemory> shared;
    uint64_t arrival = 0; // the shared RAM's last page

    explicit Vcn(const Bus &b) : bus(b), g(bus) {}
    Vcn(const Vcn &) = delete;
    ~Vcn() override { stop(); }

    void change(uint32_t reg, uint32_t clear, uint32_t set) const { g.wr(reg, (g.rd(reg) & ~clear) | set); }
    void reset_queues(uint32_t which) const { g.vw(mem + kQueues, which), g.flush(); }
    void stall(bool on) const { change(REG(VCN, UVD_POWER_STATUS), UVD_POWER_STATUS__STALL_DPG_POWER_UP_MASK, on ? UVD_POWER_STATUS__STALL_DPG_POWER_UP_MASK : 0); }
    bool power_is(uint32_t want, int ms = 100) const { return wait_reg(g, REG(VCN, UVD_POWER_STATUS), UVD_POWER_STATUS__UVD_POWER_STATUS_MASK, want, ms); }
    bool smu_power(bool on) const { // navi10_dpm_set_vcn_enable; without the feature the block always has power
        uint64_t features = 0;
        if (!smu_features(g, features)) return false;
        return !(features & f(FEATURE_VCN_PG_BIT)) ||
               smu_call(g, on ? "power up the video block" : "power down the video block", on ? PPSMC_MSG_PowerUpVcn : PPSMC_MSG_PowerDownVcn, on);
    }

    bool start(const char *fwDir) {
        const CardLock lock;
        if (!open_gpu(g, false)) return false;
        const IpInfo &ip = g_ip[VCN];
        if (ip.major != 2 || ip.minor) return printf("No video block this code knows (%u.%u.%u)\n", ip.major, ip.minor, ip.rev), false;
        if (!g.psp_runs()) return printf("The PSP does not run: run gfx-init first\n"), false;
        if (g.fresh(kVideoRuns)) {
            printf("An earlier process left the video block running\n");
            powered = true, stop();
        }
        std::vector<uint8_t> file;
        if (!load_file(std::string(fwDir) + "/navi14_vcn.bin", file)) return false;
        const Bytes b{file};
        const uint32_t version = b.u32(16);
        encoder = version >> 12 & 0xff;
        printf("Video firmware: encoder %u.%u, revision %u\n", version >> 20 & 0xf, encoder, version & 0xfff);
        Image image;
        if ((version >> 20 & 0xf) != 1 || !cut(file, "video", GFX_FW_TYPE_VCN, b.u32(24), b.u32(20), image) || image.data.size() > kVideoBytes - kImage)
            return printf("The video firmware has an unknown layout\n"), false;
        image.data.resize((image.data.size() + 0xfff) & ~size_t(0xfff));
        g.pspFence = g.fresh(kPspFence); // an earlier process counted it up
        if (!load_ip_firmware(g, image, mem + kImage)) return false;
        g.fill(mem, kImage, 0);
        g.vw(mem + kShared, 1u << 8); // AMDGPU_VCN_MULTI_QUEUE_FLAG
        if (!smu_power(true)) return false;
        powered = true;
        g.vw(kVideoRuns, 1), g.flush();
        return boot() && test();
    }

    // The registers that say what its processor runs and where are the PSP's to write: from here they take no value. It
    // takes them as a list of (address within the block, value), which it also runs again after each power saving.
    std::vector<uint32_t> list;
    void later(uint32_t offset, uint32_t value) { // SOC15_DPG_MODE_OFFSET: the always-on registers come first
        list.push_back(offset >= 0x80 ? offset - 0x80 : offset + 0xc000), list.push_back(value);
    }
#define LATER(name, value) later(mm##name, value)

    bool boot() { // vcn_v2_0_start_dpg_mode
        const auto window = [&](uint32_t low, uint32_t high, uint64_t mc) { later(low, uint32_t(mc)), later(high, uint32_t(mc >> 32)); };
        // vcn_v2_0_enable_static_power_gating: 2 for each of the ten parts
        constexpr uint32_t gated = 0xaaaaa;
        change(REG(VCN, UVD_POWER_STATUS), UVD_POWER_STATUS__UVD_POWER_STATUS_MASK, 1);
        g.wr(REG(VCN, UVD_PGFSM_CONFIG), gated);
        if (!wait_reg(g, REG(VCN, UVD_PGFSM_STATUS), 0xfffff, gated, 100)) printf("The video block's parts stay on (0x%x)\n", g.rd(REG(VCN, UVD_PGFSM_STATUS)));
        change(REG(VCN, UVD_POWER_STATUS), 0, UVD_POWER_STATUS__UVD_PG_MODE_MASK | UVD_POWER_STATUS__UVD_PG_EN_MASK);
        change(REG(MMHUB, MMVM_L2_PROTECTION_FAULT_CNTL), 0, MMVM_L2_PROTECTION_FAULT_CNTL__CLEAR_PROTECTION_FAULT_STATUS_ADDR_MASK); // so report() shows ours
        list.clear();
        LATER(UVD_CGC_CTRL, FIELD(UVD_CGC_CTRL, DYN_CLOCK_MODE, 1) | FIELD(UVD_CGC_CTRL, CLK_GATE_DLY_TIMER, 1) | FIELD(UVD_CGC_CTRL, CLK_OFF_DELAY, 4));
        LATER(UVD_CGC_GATE, 0);
        LATER(UVD_SUVD_CGC_GATE, 1);
        LATER(UVD_SUVD_CGC_CTRL, 0);
        LATER(UVD_VCPU_CNTL, FIELD(UVD_VCPU_CNTL, PRB_TIMEOUT_VAL, 0xff) | UVD_VCPU_CNTL__CLK_EN_MASK | UVD_VCPU_CNTL__MIF_WR_LOW_THRESHOLD_BP_MASK);
        LATER(UVD_MASTINT_EN, 0);
        LATER(UVD_LMI_CTRL, UVD_LMI_CTRL__WRITE_CLEAN_TIMER_EN_MASK | UVD_LMI_CTRL__REQ_MODE_MASK | UVD_LMI_CTRL__CRC_RESET_MASK |
                                UVD_LMI_CTRL__MASK_MC_URGENT_MASK | UVD_LMI_CTRL__DATA_COHERENCY_EN_MASK |
                                UVD_LMI_CTRL__VCPU_DATA_COHERENCY_EN_MASK | FIELD(UVD_LMI_CTRL, WRITE_CLEAN_TIMER, 8) | 0x100000);
        LATER(UVD_MPC_CNTL, FIELD(UVD_MPC_CNTL, REPLACEMENT_MODE, 2));
        LATER(UVD_MPC_SET_MUXA0, FIELD(UVD_MPC_SET_MUXA0, VARA_1, 1) | FIELD(UVD_MPC_SET_MUXA0, VARA_2, 2) |
                                     FIELD(UVD_MPC_SET_MUXA0, VARA_3, 3) | FIELD(UVD_MPC_SET_MUXA0, VARA_4, 4));
        LATER(UVD_MPC_SET_MUXB0, FIELD(UVD_MPC_SET_MUXB0, VARB_1, 1) | FIELD(UVD_MPC_SET_MUXB0, VARB_2, 2) |
                                     FIELD(UVD_MPC_SET_MUXB0, VARB_3, 3) | FIELD(UVD_MPC_SET_MUXB0, VARB_4, 4));
        LATER(UVD_MPC_SET_MUX, FIELD(UVD_MPC_SET_MUX, SET_1, 1) | FIELD(UVD_MPC_SET_MUX, SET_2, 2));
        // vcn_v2_0_mc_resume_dpg_mode; 0: the PSP knows where it put the firmware and its stack
        window(mmUVD_LMI_VCPU_CACHE_64BIT_BAR_LOW, mmUVD_LMI_VCPU_CACHE_64BIT_BAR_HIGH, 0);
        LATER(UVD_VCPU_CACHE_OFFSET0, 0);
        LATER(UVD_VCPU_CACHE_SIZE0, 0);
        window(mmUVD_LMI_VCPU_CACHE1_64BIT_BAR_LOW, mmUVD_LMI_VCPU_CACHE1_64BIT_BAR_HIGH, 0);
        LATER(UVD_VCPU_CACHE_OFFSET1, 0);
        LATER(UVD_VCPU_CACHE_SIZE1, kStackBytes);
        window(mmUVD_LMI_VCPU_CACHE2_64BIT_BAR_LOW, mmUVD_LMI_VCPU_CACHE2_64BIT_BAR_HIGH, g.mc(mem + kContext));
        LATER(UVD_VCPU_CACHE_OFFSET2, 0);
        LATER(UVD_VCPU_CACHE_SIZE2, kContextBytes);
        window(mmUVD_LMI_VCPU_NC0_64BIT_BAR_LOW, mmUVD_LMI_VCPU_NC0_64BIT_BAR_HIGH, g.mc(mem + kShared));
        LATER(UVD_VCPU_NONCACHE_OFFSET0, 0);
        LATER(UVD_VCPU_NONCACHE_SIZE0, 0x1000);
        LATER(UVD_GFX10_ADDR_CONFIG, g.rd(REG(GC, GB_ADDR_CONFIG)));
        LATER(UVD_REG_XX_MASK, 0x10);
        LATER(UVD_RBC_XX_IB_REG_CHECK, 3);
        LATER(UVD_SOFT_RESET, 0);
        LATER(UVD_LMI_CTRL2, FIELD(UVD_LMI_CTRL2, RE_OFLD_MIF_WR_REQ_NUM, 0x1f));
        LATER(UVD_MASTINT_EN, UVD_MASTINT_EN__VCPU_EN_MASK);
        Image image;
        image.name = "video registers", image.type = GFX_FW_TYPE_VCN0_RAM;
        const auto *bytes = reinterpret_cast<const uint8_t *>(list.data());
        image.data.assign(bytes, bytes + list.size() * 4);
        if (!load_ip_firmware(g, image, mem + kImage)) return false; // amdgpu_vcn_psp_update_sram
        // The decoding ring
        const uint64_t ring = g.mc(mem + kDecodeRing);
        g.wr(REG(VCN, UVD_RBC_RB_CNTL), FIELD(UVD_RBC_RB_CNTL, RB_BUFSZ, std::countr_zero(kRingDwords * 4)) | FIELD(UVD_RBC_RB_CNTL, RB_BLKSZ, 1) |
                                            FIELD(UVD_RBC_RB_CNTL, RB_NO_FETCH, 1) | FIELD(UVD_RBC_RB_CNTL, RB_NO_UPDATE, 1) |
                                            FIELD(UVD_RBC_RB_CNTL, RB_RPTR_WR_EN, 1));
        stall(true);
        reset_queues(kDecodeReset);
        g.wr(REG(VCN, UVD_RBC_RB_WPTR_CNTL), 0);
        g.wr(REG(VCN, UVD_RBC_RB_RPTR_ADDR), uint32_t(ring >> 32) >> 2);
        g.wr(REG(VCN, UVD_LMI_RBC_RB_64BIT_BAR_LOW), uint32_t(ring));
        g.wr(REG(VCN, UVD_LMI_RBC_RB_64BIT_BAR_HIGH), uint32_t(ring >> 32));
        g.wr(REG(VCN, UVD_RBC_RB_RPTR), 0);
        g.wr(REG(VCN, UVD_SCRATCH2), 0);
        decodeAt = g.rd(REG(VCN, UVD_RBC_RB_RPTR));
        g.wr(REG(VCN, UVD_RBC_RB_WPTR), decodeAt);
        reset_queues(0);
        stall(false);
        g.rd(REG(VCN, UVD_STATUS));
        return true;
    }
#undef LATER

    // The encoding rings work only while the block's own power saving pauses (vcn_v2_0_pause_dpg_mode). It stays so until
    // stop(), and decoding goes on.
    bool pause() {
        if (paused) return true;
        constexpr uint32_t ack = UVD_DPG_PAUSE__NJ_PAUSE_DPG_ACK_MASK;
        const uint32_t reg = REG(VCN, UVD_DPG_PAUSE);
        if (!power_is(1)) return false;
        change(reg, ack, UVD_DPG_PAUSE__NJ_PAUSE_DPG_REQ_MASK);
        paused = true;
        if (!wait_reg(g, reg, ack, ack, 100)) return false;
        stall(true);
        reset_queues(kEncodeReset);
        const auto ring = [&](uint32_t low, uint32_t high, uint32_t size, uint32_t rptr, uint32_t wptr, uint32_t at) {
            g.wr(low, uint32_t(g.mc(mem + at))), g.wr(high, uint32_t(g.mc(mem + at) >> 32)), g.wr(size, kRingDwords), g.wr(rptr, 0), g.wr(wptr, 0);
        };
        ring(REG(VCN, UVD_RB_BASE_LO), REG(VCN, UVD_RB_BASE_HI), REG(VCN, UVD_RB_SIZE), REG(VCN, UVD_RB_RPTR), REG(VCN, UVD_RB_WPTR), kEncodeRing);
        ring(REG(VCN, UVD_RB_BASE_LO2), REG(VCN, UVD_RB_BASE_HI2), REG(VCN, UVD_RB_SIZE2), REG(VCN, UVD_RB_RPTR2), REG(VCN, UVD_RB_WPTR2), kIdleRing);
        encodeAt = 0;
        reset_queues(kDecodeReset);
        g.wr(REG(VCN, UVD_RBC_RB_WPTR), g.rd(REG(VCN, UVD_SCRATCH2)) & 0x7fffffff);
        reset_queues(0);
        stall(false);
        return power_is(2); // UVD_PGFSM_CONFIG__UVDM_UVDU_PWR_ON
    }

    void report() const { // for a block that does not answer
        const struct { const char *name; uint32_t reg; } all[] = {
            {"status", REG(VCN, UVD_STATUS)}, {"processor", REG(VCN, UVD_VCPU_CNTL)}, {"power", REG(VCN, UVD_POWER_STATUS)},
            {"tiles", REG(VCN, UVD_PGFSM_STATUS)}, {"memory", REG(VCN, UVD_LMI_STATUS)}, {"pause", REG(VCN, UVD_DPG_PAUSE)},
            {"code", REG(VCN, UVD_LMI_VCPU_CACHE_64BIT_BAR_LOW)}, {"decoding read", REG(VCN, UVD_RBC_RB_RPTR)},
            {"write", REG(VCN, UVD_RBC_RB_WPTR)}, {"encoding read", REG(VCN, UVD_RB_RPTR)}, {"write", REG(VCN, UVD_RB_WPTR)},
            {"hub fault", REG(MMHUB, MMVM_L2_PROTECTION_FAULT_STATUS)}, {"at page", REG(MMHUB, MMVM_L2_PROTECTION_FAULT_ADDR_LO32)},
            {"and", REG(MMHUB, MMVM_L2_PROTECTION_FAULT_ADDR_HI32)}};
        printf(" ");
        for (const auto &r : all) printf(" %s 0x%x", r.name, g.rd(r.reg));
        unsigned context = 0; // what its processor wrote
        for (uint32_t i = 0; i < kContextBytes; i += 4) context += g.fresh(mem + kContext + i) != 0;
        printf(", context %u dwords\n", context);
    }

    void put(uint32_t ring, uint32_t &at, const std::vector<uint32_t> &packets) const {
        for (const uint32_t v : packets) g.vw(mem + ring + at * 4, v), at = (at + 1) % kRingDwords;
        g.flush();
    }
    void decode(std::vector<uint32_t> p) {
        while (p.size() % 16) p.insert(p.end(), {NOTHING, 0});
        put(kDecodeRing, decodeAt, p);
        g.wr(REG(VCN, UVD_SCRATCH2), decodeAt | 0x80000000); // where the block finds it after saving power
        g.wr(REG(VCN, UVD_RBC_RB_WPTR), decodeAt);
    }
    void encode(std::vector<uint32_t> p) {
        p.resize((p.size() + 63) & ~size_t(63)); // 0 is VCN_ENC_CMD_NO_OP
        put(kEncodeRing, encodeAt, p);
        g.wr(REG(VCN, UVD_RB_WPTR), encodeAt);
    }
    bool test() {
        const bool ok = run({});
        printf("The video block %s\n", ok ? "runs" : "DOES NOT ANSWER");
        return ok;
    }

    bool run(const std::vector<uint32_t> &ib, VideoWork what = VideoWork::Decode) override {
        if (stuck || ib.size() * 4 > kIbBytes) return false;
        const uint64_t from = g.mc(mem + kIb), to = g.mc(mem + kFence);
        if (!ib.empty()) g.copy(mem + kIb, ib.data(), ib.size() * 4);
        // A fence in shared RAM comes after the pictures there, on the same way
        volatile uint32_t *const arrived = shared.empty() ? nullptr : reinterpret_cast<volatile uint32_t *>(shared.back().cpu + shared.back().bytes - 4096);
        std::vector<uint64_t> fences = {to};
        if (arrived) fences.push_back(arrival);
        ++fence;
        std::vector<uint32_t> p;
        bool ok = true;
        if (what == VideoWork::Decode) { // type 0 packets: a register and its value
            constexpr uint32_t command = 0x80000000; // VCN_DEC_KMD_CMD
            p = {DATA0, 0, CMD, command | START << 1};
            if (!ib.empty()) p.insert(p.end(), {IB_VMID, 0, IB_LOW, uint32_t(from), IB_HIGH, uint32_t(from >> 32), IB_SIZE, uint32_t(ib.size())});
            for (const uint64_t at : fences)
                p.insert(p.end(), {CONTEXT_ID, fence, DATA0, uint32_t(at), DATA1, uint32_t(at >> 32), CMD, command | FENCE << 1});
            p.insert(p.end(), {DATA0, 0, DATA1, 0, CMD, command | TRAP << 1, CMD, command | END << 1});
            decode(std::move(p));
        } else if ((ok = pause())) {
            if (!ib.empty()) p = {2, 0, uint32_t(from), uint32_t(from >> 32), uint32_t(ib.size())}; // VCN_ENC_CMD_IB in VMID 0
            for (const uint64_t at : fences) p.insert(p.end(), {3, uint32_t(at), uint32_t(at >> 32), fence});
            p.insert(p.end(), {4, 1}); // TRAP, END
            encode(std::move(p));
        }
        if (ok && wait_for([&] { return g.fresh(mem + kFence) == fence && (!arrived || (discard_cache(arrived, 4), *arrived == fence)); }, 2000))
            return true;
        printf("The video block stopped at fence %u, not %u%s\n", g.fresh(mem + kFence), fence, ok ? "" : ": its power saving does not pause");
        report();
        stuck = true;
        return false;
    }
    uint64_t address(uint64_t offset) const override { return g.mc(offset); }
    uint32_t interface() const override { return encoder; }
    uint32_t generation() const override { return 2; }

    // amdgpu_vm.h: AMDGPU_PTE_VALID, SYSTEM, SNOOPED, READABLE, WRITEABLE; without RAM the fault page again (start_memory_hubs)
    bool point(bool there) {
        uint64_t entry = kGartTable + kVideoShare / 4096 * 8;
        for (const HostMemory &m : shared)
            for (uint64_t at = 0; at < m.bytes; at += 4096, entry += 8) {
                const uint64_t pte = (there ? (m.bus + at) | 0x67 : g.pa(kFaultPage) | 0x71) | uint64_t(kMtypeUc) << 48;
                g.vw(entry, uint32_t(pte)), g.vw(entry + 4, uint32_t(pte >> 32));
            }
        g.flush();
        bool ok = false;
        FLUSH_HUB(g, MMHUB, MM, ok);
        if (!there) shared.clear();
        return ok;
    }
    uint64_t share(const std::vector<HostMemory> &pieces) override {
        if (!shared.empty() && shared == pieces) return kVideoShare;
        uint64_t bytes = 0;
        for (const HostMemory &m : pieces) {
            if (!m.bus || !m.bytes || (m.bus | m.bytes) % 4096) return 0;
            bytes += m.bytes;
        }
        if (stuck || !bytes || bytes > kGartBytes - kVideoShare) return 0;
        const CardLock lock;
        if (!shared.empty()) point(false);
        shared = pieces;
        if (point(true)) return arrival = kVideoShare + bytes - 4096, kVideoShare;
        printf("The video block does not get RAM: the TLB flush timed out\n"), point(false);
        return 0;
    }

    void stop() { // vcn_v2_0_stop_dpg_mode
        if (!powered) return;
        const CardLock lock;
        powered = false;
        // While the encoding part has no power, all its pointers read 0xdeadbeef
        const auto drained = [&](uint32_t rptr, uint32_t wptr, uint32_t mask = ~0u) { return wait_reg(g, rptr, ~0u, g.rd(wptr) & mask, 1000); };
        change(REG(VCN, UVD_DPG_PAUSE), UVD_DPG_PAUSE__NJ_PAUSE_DPG_REQ_MASK | UVD_DPG_PAUSE__NJ_PAUSE_DPG_ACK_MASK, 0);
        paused = false;
        const bool ok = power_is(1) && drained(REG(VCN, UVD_RB_RPTR), REG(VCN, UVD_RB_WPTR)) && drained(REG(VCN, UVD_RB_RPTR2), REG(VCN, UVD_RB_WPTR2)) &&
                        drained(REG(VCN, UVD_RBC_RB_RPTR), REG(VCN, UVD_RBC_RB_WPTR), 0x7fffffff) && power_is(1);
        if (!ok)
            printf("The video block did not stop cleanly (power 0x%x; read and write pointers: encoding 0x%x 0x%x, 0x%x 0x%x, decoding 0x%x 0x%x)\n",
                   g.rd(REG(VCN, UVD_POWER_STATUS)), g.rd(REG(VCN, UVD_RB_RPTR)), g.rd(REG(VCN, UVD_RB_WPTR)), g.rd(REG(VCN, UVD_RB_RPTR2)),
                   g.rd(REG(VCN, UVD_RB_WPTR2)), g.rd(REG(VCN, UVD_RBC_RB_RPTR)), g.rd(REG(VCN, UVD_RBC_RB_WPTR)));
        change(REG(VCN, UVD_POWER_STATUS), UVD_POWER_STATUS__UVD_PG_MODE_MASK, 0);
        g.rd(REG(VCN, UVD_STATUS));
        smu_power(false);
        if (!shared.empty()) point(false);
        g.vw(kVideoRuns, 0), g.flush();
    }
};
