#include "prt_typedef.h"
#include "prt_module.h"
#include "prt_errno.h"
#include "mmu.h"
#include "prt_task.h"
#include "cpu_config.h"

extern U64 g_mmu_page_begin;
extern U64 g_mmu_page_end;

static mmu_mmap_region_s g_mem_map_info[] = {
    {
        .virt      = MMU_IMAGE_ADDR,
        .phys      = MMU_IMAGE_ADDR,
        .size      = 0x1000000,
        .max_level = 0x2,
        .attrs     = MMU_ATTR_CACHE_SHARE | MMU_ACCESS_RWX,
    }, {
        .virt      = MMU_GIC_ADDR,
        .phys      = MMU_GIC_ADDR,
        .size      = 0x1000000,
        .max_level = 0x2,
        .attrs     = MMU_ATTR_DEVICE_NGNRNE | MMU_ACCESS_RWX,
    }, {    
        .virt      = MMU_UART_ADDR,
        .phys      = MMU_UART_ADDR,
        .size      = 0x2000,
        .max_level = 0x2,
        .attrs     = MMU_ATTR_DEVICE_NGNRNE | MMU_ACCESS_RWX,
    }
};

/* 高地址区映射表（TTBR1_EL1，39位规范高地址 0xFFFFFF80_xxxxxxxx） */
static mmu_mmap_region_s g_mem_map_high_info[] = {
    {
        .virt      = MMU_HIGH_VA_BASE | MMU_IMAGE_ADDR,
        .phys      = MMU_IMAGE_ADDR,
        .size      = 0x1000000,
        .max_level = 0x2,
        .attrs     = MMU_ATTR_CACHE_SHARE | MMU_ACCESS_RWX,
    }, {
        .virt      = MMU_HIGH_VA_BASE | MMU_GIC_ADDR,
        .phys      = MMU_GIC_ADDR,
        .size      = 0x1000000,
        .max_level = 0x2,
        .attrs     = MMU_ATTR_DEVICE_NGNRNE | MMU_ACCESS_RWX,
    }, {
        .virt      = MMU_HIGH_VA_BASE | MMU_UART_ADDR,
        .phys      = MMU_UART_ADDR,
        .size      = 0x2000,
        .max_level = 0x2,
        .attrs     = MMU_ATTR_DEVICE_NGNRNE | MMU_ACCESS_RWX,
    }
};

static mmu_ctrl_s g_mmu_ctrl = { 0 };

static U64 mmu_get_tcr(U32 *pips, U32 *pva_bits)
{
    U64 max_addr = 0;
    U64 ips, va_bits;
    U64 tcr;
    U32 i;
    U32 mmu_table_num = sizeof(g_mem_map_info) / sizeof(mmu_mmap_region_s);

    for (i = 0; i < mmu_table_num; ++i) {
        max_addr = MAX(max_addr, g_mem_map_info[i].phys + g_mem_map_info[i].size);
    }

    if (max_addr > (1ULL << MMU_BITS_44)) {
        ips = MMU_PHY_ADDR_LEVEL_5;
    } else if (max_addr > (1ULL << MMU_BITS_42)) {
        ips = MMU_PHY_ADDR_LEVEL_4;
    } else if (max_addr > (1ULL << MMU_BITS_40)) {
        ips = MMU_PHY_ADDR_LEVEL_3;
    } else if (max_addr > (1ULL << MMU_BITS_36)) {
        ips = MMU_PHY_ADDR_LEVEL_2;
    } else if (max_addr > (1ULL << MMU_BITS_32)) {
        ips = MMU_PHY_ADDR_LEVEL_1;
    } else {
        ips = MMU_PHY_ADDR_LEVEL_0;
    }

    /* 上下地址区均使用 39-bit VA（T0SZ=25, T1SZ=25），4K 粒度由 Level 1 起始 */
    va_bits = MMU_BITS_39;
    tcr = TCR_IPS(ips);

    if (g_mmu_ctrl.granule == MMU_GRANULE_4K) {
        tcr |= TCR_TG0_4K | TCR_SHARED_INNER | TCR_ORGN_WBWA | TCR_IRGN_WBWA;
        tcr |= TCR_TG1_4K | TCR_SHARED1_INNER | TCR_ORGN1_WBWA | TCR_IRGN1_WBWA;
    } else {
        tcr |= TCR_TG0_64K | TCR_SHARED_INNER | TCR_ORGN_WBWA | TCR_IRGN_WBWA;
    }

    tcr |= TCR_T0SZ(va_bits) | TCR_T1SZ(va_bits);

    if (pips != NULL) {
        *pips = ips;
    }

    if (pva_bits != NULL) {
        *pva_bits = (U32)va_bits;
    }

    return tcr;
}

static U32 mmu_get_pte_type(U64 const *pte)
{
    return (U32)(*pte & PTE_TYPE_MASK);
}

static U32 mmu_level2shift(U32 level)
{
    if (g_mmu_ctrl.granule == MMU_GRANULE_4K) {
        return (U32)(MMU_BITS_12 + MMU_BITS_9 * (MMU_LEVEL_3 - level));
    } else {
        return (U32)(MMU_BITS_16 + MMU_BITS_13 * (MMU_LEVEL_3 - level));
    }
}

static U64 *mmu_find_pte(U64 tableRoot, U64 addr, U32 level)
{
    U64 *pte = NULL;
    U64 idx;
    U32 i;

    if (level < g_mmu_ctrl.start_level) {
        return NULL;
    }

    pte = (U64 *)tableRoot;
    
    for (i = g_mmu_ctrl.start_level; i < MMU_LEVEL_MAX; ++i) {
        if (g_mmu_ctrl.granule == MMU_GRANULE_4K) {
            idx = (addr >> mmu_level2shift(i)) & 0x1FF;
        } else {
            idx = (addr >> mmu_level2shift(i)) & 0x1FFF;
        }
        
        pte += idx;
        
        if (i == level) {
            return pte;
        }
        
        if (mmu_get_pte_type(pte) != PTE_TYPE_TABLE) {
            return NULL;
        }
        
        if (g_mmu_ctrl.granule == MMU_GRANULE_4K) {
            pte = (U64 *)(*pte & PTE_TABLE_ADDR_MARK_4K);
        } else {
            pte = (U64 *)(*pte & PTE_TABLE_ADDR_MARK_64K);
        }
    }
    
    return NULL;
}

static U64 *mmu_create_table(void)
{
    U32 pt_len;
    U64 *new_table = (U64 *)g_mmu_ctrl.tlb_fillptr;
    
    if (g_mmu_ctrl.granule == MMU_GRANULE_4K) {
        pt_len = MAX_PTE_ENTRIES_4K * sizeof(U64);
    } else {
        pt_len = MAX_PTE_ENTRIES_64K * sizeof(U64);
    }
    
    g_mmu_ctrl.tlb_fillptr += pt_len;
    
    if (g_mmu_ctrl.tlb_fillptr - g_mmu_ctrl.tlb_addr > g_mmu_ctrl.tlb_size) {
        return NULL;
    }
    
    // (void)memset_s((void *)new_table, MAX_PTE_ENTRIES_64K * sizeof(U64), 0, pt_len);
    U64 *tmp = new_table;
    for(int i = 0; i < pt_len; i+=sizeof(U64)){
        *tmp = 0;
        tmp++;
    }

    return new_table;
}

static void mmu_set_pte_table(U64 *pte, U64 *table)
{
    *pte = PTE_TYPE_TABLE | (U64)table;
}

static S32 mmu_add_map_pte_process(mmu_mmap_region_s const *map, U64 *pte, U64 phys, U32 level)
{
    U64 *new_table = NULL;
    
    if (level < map->max_level) {
        if (mmu_get_pte_type(pte) == PTE_TYPE_FAULT) {
            new_table = mmu_create_table();
            if (new_table == NULL) {
                return -1;
            }
            mmu_set_pte_table(pte, new_table);
        }
    } else if (level == MMU_LEVEL_3) {
        *pte = phys | map->attrs | PTE_TYPE_PAGE;
    } else {
        *pte = phys | map->attrs | PTE_TYPE_BLOCK;
    }
    
    return 0;
}

static S32 mmu_add_map(U64 tableRoot, mmu_mmap_region_s const *map)
{
    U64 virt = map->virt;
    U64 phys = map->phys;
    U64 max_level = map->max_level;
    U64 start_level = g_mmu_ctrl.start_level;
    U64 block_size = 0;
    U64 map_size = 0;
    U32 level;
    U64 *pte = NULL;
    S32 ret;

    if (map->max_level <= start_level) {
        return -2;
    }

    while (map_size < map->size) {
        for (level = start_level; level <= max_level; ++level) {
            pte = mmu_find_pte(tableRoot, virt, level);
            if (pte == NULL) {
                return -3;
            }
            
            ret = mmu_add_map_pte_process(map, pte, phys, level);
            if (ret) {
                return ret;
            }
            
            if (level != start_level) {
                block_size = 1ULL << mmu_level2shift(level);
            }
        }
        
        virt += block_size;
        phys += block_size;
        map_size += block_size;
    }
    
    return 0;
}

static inline void mmu_set_ttbr_tcr_mair(U64 ttbr0, U64 ttbr1, U64 tcr, U64 attr)
{
    OS_EMBED_ASM("dsb sy");

    OS_EMBED_ASM("msr ttbr0_el1, %0" : : "r" (ttbr0) : "memory");
    OS_EMBED_ASM("msr ttbr1_el1, %0" : : "r" (ttbr1) : "memory");
    OS_EMBED_ASM("msr tcr_el1, %0" : : "r" (tcr) : "memory");
    OS_EMBED_ASM("msr mair_el1, %0" : : "r" (attr) : "memory");

    OS_EMBED_ASM("isb");
}

static S32 mmu_build_table_set(mmu_mmap_region_s const *mem_map, U32 mem_region_num, U64 *out_root)
{
    U32 i;
    S32 ret;
    U64 *new_table = mmu_create_table();
    if (new_table == NULL) {
        return 1;
    }

    for (i = 0; i < mem_region_num; ++i) {
        ret = mmu_add_map((U64)new_table, &mem_map[i]);
        if (ret) {
            return ret;
        }
    }

    *out_root = (U64)new_table;
    return 0;
}

static U32 mmu_setup_pgtables(mmu_mmap_region_s *low_map, U32 low_num,
                              mmu_mmap_region_s *high_map, U32 high_num,
                              U64 tlb_addr, U64 tlb_len, U32 granule)
{
    S32 ret;
    U64 tcr;

    g_mmu_ctrl.tlb_addr = tlb_addr;
    g_mmu_ctrl.tlb_size = tlb_len;
    g_mmu_ctrl.tlb_fillptr = tlb_addr;
    g_mmu_ctrl.granule = granule;
    g_mmu_ctrl.start_level = 0;

    tcr = mmu_get_tcr(NULL, &g_mmu_ctrl.va_bits);

    if (g_mmu_ctrl.granule == MMU_GRANULE_4K) {
        if (g_mmu_ctrl.va_bits <= MMU_BITS_39) {
            g_mmu_ctrl.start_level = MMU_LEVEL_1;
        } else {
            g_mmu_ctrl.start_level = MMU_LEVEL_0;
        }
    } else {
        if (g_mmu_ctrl.va_bits <= MMU_BITS_36) {
            g_mmu_ctrl.start_level = MMU_LEVEL_2;
        } else {
            g_mmu_ctrl.start_level = MMU_LEVEL_1;
            return 3;
        }
    }

    ret = mmu_build_table_set(low_map, low_num, &g_mmu_ctrl.ttbr0_addr);
    if (ret) {
        return (U32)ret;
    }

    ret = mmu_build_table_set(high_map, high_num, &g_mmu_ctrl.ttbr1_addr);
    if (ret) {
        return (U32)ret;
    }

    mmu_set_ttbr_tcr_mair(g_mmu_ctrl.ttbr0_addr, g_mmu_ctrl.ttbr1_addr, tcr, MEMORY_ATTRIBUTES);

    return 0;
}

static S32 mmu_setup(void)
{
    S32 ret;
    U64 page_addr;
    U64 page_len;

    page_addr = (U64)&g_mmu_page_begin;
    page_len = (U64)&g_mmu_page_end - (U64)&g_mmu_page_begin;

    ret = (S32)mmu_setup_pgtables(
        g_mem_map_info, (sizeof(g_mem_map_info) / sizeof(mmu_mmap_region_s)),
        g_mem_map_high_info, (sizeof(g_mem_map_high_info) / sizeof(mmu_mmap_region_s)),
        page_addr, page_len, MMU_GRANULE_4K);
    if (ret) {
        return ret;
    }

    return 0;
}

extern U32 PRT_Printf(const char *format, ...);

static U64 mmu_translate_el1(U64 va)
{
    U64 par;
    OS_EMBED_ASM(
        "at s1e1r, %1\n"
        "isb\n"
        "mrs %0, par_el1\n"
        : "=r"(par)
        : "r"(va)
        : "memory");
    return par;
}

static U32 mmu_check_va(const char *label, U64 va, U64 expectedPa)
{
    U64 par = mmu_translate_el1(va);
    U32 fault = (U32)(par & 1ULL);
    U64 pa = (par & 0x0000FFFFFFFFF000ULL) | (va & 0xFFFULL);
    U32 attr = (U32)((par >> 56) & 0xFFULL);
    U32 sh = (U32)((par >> 7) & 0x3ULL);
    PRT_Printf("[MMU-AT] %-14s VA=0x%016lx -> PA=0x%08lx (F=%u, ATTR=0x%02x, SH=%u, PAR=0x%016lx)\n",
               label, (unsigned long)va, (unsigned long)pa,
               fault, attr, sh, (unsigned long)par);
    return (fault == 0U && pa == expectedPa) ? 1U : 0U;
}

static void mmu_print_region_table(const char *tag, U64 tableRoot, mmu_mmap_region_s const *regions, U32 cnt)
{
    for (U32 i = 0; i < cnt; ++i) {
        U64 *pte = mmu_find_pte(tableRoot, regions[i].virt, (U32)regions[i].max_level);
        U64 pteVal = (pte != NULL) ? *pte : 0ULL;
        U32 pteType = (U32)(pteVal & PTE_TYPE_MASK);
        PRT_Printf("[%s%u] VA=0x%016lx PA=0x%08lx size=0x%lx max_lvl=%lu attrs=0x%lx PTE=0x%016lx(type=%u)\n",
                   tag, i,
                   (unsigned long)regions[i].virt,
                   (unsigned long)regions[i].phys,
                   (unsigned long)regions[i].size,
                   (unsigned long)regions[i].max_level,
                   (unsigned long)regions[i].attrs,
                   (unsigned long)pteVal,
                   pteType);
    }
}

void OsMmuPrintVerifyInfo(uintptr_t codeVa)
{
    U64 sctlr = get_sctlr();
    U64 ttbr0 = 0;
    U64 ttbr1 = 0;
    U64 tcr = 0;
    U64 mair = 0;
    U64 spVal = 0;
    OS_EMBED_ASM("mrs %0, ttbr0_el1" : "=r"(ttbr0));
    OS_EMBED_ASM("mrs %0, ttbr1_el1" : "=r"(ttbr1));
    OS_EMBED_ASM("mrs %0, tcr_el1"   : "=r"(tcr));
    OS_EMBED_ASM("mrs %0, mair_el1"  : "=r"(mair));
    OS_EMBED_ASM("mov %0, sp"        : "=r"(spVal));

    U32 mBit = (U32)((sctlr & CR_M) ? 1U : 0U);
    U32 cBit = (U32)((sctlr & CR_C) ? 1U : 0U);
    U32 iBit = (U32)((sctlr & CR_I) ? 1U : 0U);
    PRT_Printf("[MMU-REG] SCTLR_EL1=0x%08lx (M=%u, C=%u, I=%u)\n",
               (unsigned long)sctlr, mBit, cBit, iBit);
    PRT_Printf("[MMU-REG] TTBR0_EL1=0x%08lx, TTBR1_EL1=0x%08lx, TCR_EL1=0x%016lx, MAIR_EL1=0x%016lx\n",
               (unsigned long)ttbr0, (unsigned long)ttbr1, (unsigned long)tcr, (unsigned long)mair);
    PRT_Printf("[MMU-TBL] pool=[0x%08lx, 0x%08lx), used=0x%lx bytes, granule=4K, start_level=%u, va_bits=%u\n",
               (unsigned long)g_mmu_ctrl.tlb_addr,
               (unsigned long)(g_mmu_ctrl.tlb_addr + g_mmu_ctrl.tlb_size),
               (unsigned long)(g_mmu_ctrl.tlb_fillptr - g_mmu_ctrl.tlb_addr),
               g_mmu_ctrl.start_level, g_mmu_ctrl.va_bits);

    mmu_print_region_table("MMU-T0-", g_mmu_ctrl.ttbr0_addr, g_mem_map_info,
                           sizeof(g_mem_map_info) / sizeof(mmu_mmap_region_s));
    mmu_print_region_table("MMU-T1-", g_mmu_ctrl.ttbr1_addr, g_mem_map_high_info,
                           sizeof(g_mem_map_high_info) / sizeof(mmu_mmap_region_s));

    U32 okLow = 1U;
    okLow &= mmu_check_va("low_main", (U64)codeVa, (U64)codeVa);
    okLow &= mmu_check_va("low_stack", spVal, spVal);
    okLow &= mmu_check_va("low_pgtable", (U64)&g_mmu_page_begin, (U64)&g_mmu_page_begin);
    okLow &= mmu_check_va("low_gic", (U64)MMU_GIC_ADDR, (U64)MMU_GIC_ADDR);
    okLow &= mmu_check_va("low_uart", (U64)MMU_UART_ADDR, (U64)MMU_UART_ADDR);

    U32 okHigh = 1U;
    okHigh &= mmu_check_va("high_main", MMU_HIGH_VA_BASE | (U64)codeVa, (U64)codeVa);
    okHigh &= mmu_check_va("high_stack", MMU_HIGH_VA_BASE | spVal, spVal);
    okHigh &= mmu_check_va("high_pgtable", MMU_HIGH_VA_BASE | (U64)&g_mmu_page_begin, (U64)&g_mmu_page_begin);
    okHigh &= mmu_check_va("high_gic", MMU_HIGH_VA_BASE | (U64)MMU_GIC_ADDR, (U64)MMU_GIC_ADDR);
    okHigh &= mmu_check_va("high_uart", MMU_HIGH_VA_BASE | (U64)MMU_UART_ADDR, (U64)MMU_UART_ADDR);

    U32 lowWord = *(volatile U32 *)codeVa;
    U32 highWord = *(volatile U32 *)(uintptr_t)(MMU_HIGH_VA_BASE | (U64)codeVa);
    U32 aliasOk = (lowWord == highWord) ? 1U : 0U;
    PRT_Printf("[MMU-ALIAS] insn@low=0x%08x vs insn@high=0x%08x -> %s\n",
               lowWord, highWord, aliasOk ? "MATCH" : "MISMATCH");

    uintptr_t prevUart = OsUartGetTxBase();
    uintptr_t highUart = (uintptr_t)(MMU_HIGH_VA_BASE | (U64)MMU_UART_ADDR);
    OsUartSetTxBase(highUart);
    PRT_Printf("[UART-HIGH] TX channel switched: 0x%08lx (TTBR0) -> 0x%016lx (TTBR1)\n",
               (unsigned long)prevUart, (unsigned long)OsUartGetTxBase());

    U32 passed = (mBit & cBit & iBit) && okLow && okHigh && aliasOk;
    PRT_Printf("[L8-CHECK] mmu_active=%u, low_va_ok=%u, high_va_ok=%u, alias_ok=%u -> %s\n",
               (mBit & cBit & iBit), okLow, okHigh, aliasOk, passed ? "PASS" : "FAIL");
}

S32 mmu_init(void)
{
    S32 ret;

    ret = mmu_setup();
    if (ret) {
        return ret;
    }

    os_asm_invalidate_dcache_all();
    os_asm_invalidate_icache_all();
    os_asm_invalidate_tlb_all();

    set_sctlr(get_sctlr() | CR_C | CR_M | CR_I);

    return 0;
}