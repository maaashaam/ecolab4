/*
 * <кодировка символов>
 *   Cyrillic (UTF-8 with signature) - Codepage 65001
 * </кодировка символов>
 *
 * <сводка>
 *   EcoVFB1
 * </сводка>
 *
 * <описание>
 *   Данный исходный файл является точкой входа
 * </описание>
 *
 * <автор>
 *   Copyright (c) 2018 Vladimir Bashev. All rights reserved.
 * </автор>
 *
 */

#include "IEcoSystem1.h"
#include "IdEcoMemoryManager1.h"
#include "IdEcoMemoryManager1Lab.h"
#include "IEcoVirtualMemory1.h"
#include "IEcoTaskScheduler1.h"
#include "IdEcoTaskScheduler1Lab.h"
#include "IdEcoTimer1.h"
#include "IEcoSystemTimer1.h"
#include "IdEcoInterfaceBus1.h"
#include "IdEcoFileSystemManagement1.h"
#include "IEcoInterfaceBus1MemExt.h"
#include "IdEcoIPCCMailbox1.h"
#include "IdEcoVFB1.h"
#include "IEcoVBIOS1Video.h"
#include "IdEcoMutex1Lab.h"
#include "IdEcoSemaphore1Lab.h"

extern char_t __heap_start__;

IEcoMutex1* g_pIMutex = 0;
IEcoSemaphore1* g_pISemaphore = 0;

IEcoVBIOS1Video* g_pIVideo = 0;
IEcoSystemTimer1* g_pISysTimer = 0;

#define TASK_DUR_US  (4000000ul)
#define STEP_US      (50000ul)
#define BAR_LEN      (42)
#define SCREEN_COLS  (80)
#define SPIN_X (SCREEN_COLS - 10)

static uint64_t g_t0 = 0;
static char_t g_spin[2] = {0, 0};
static uint8_t g_done_count = 0;

static void u64_to_dec(uint64_t v, char_t* out, uint32_t out_sz) {
    char_t tmp[32];
    uint32_t i = 0;
    uint32_t j = 0;
    if (out == 0 || out_sz == 0) {
        return;
    }
    if (v == 0) {
        if (out_sz >= 2) {
            out[0] = '0';
            out[1] = 0;
        }
        return;
    }
    while (v > 0 && i < sizeof(tmp)) {
        tmp[i++] = (char_t)('0' + (v % 10));
        v /= 10;
    }
    if (i + 1 > out_sz) {
        i = out_sz - 1;
    }
    while (i > 0) {
        out[j++] = tmp[--i];
    }
    out[j] = 0;
}

static uint16_t str_len(const char_t* s, uint16_t maxLen) {
    uint16_t n = 0;
    if (s == 0) return 0;
    while (n < maxLen && s[n] != 0) {
        n++;
    }
    return n;
}

static void write_line(uint16_t y, byte_t color, const char_t* s) {
    char_t buf[SCREEN_COLS];
    uint16_t i;
    uint16_t n = str_len(s, SCREEN_COLS);
    for (i = 0; i < SCREEN_COLS; ++i) {
        buf[i] = ' ';
    }
    for (i = 0; i < n; ++i) {
        buf[i] = s[i];
    }
    if (g_pIVideo != 0) {
        g_pIVideo->pVTbl->WriteString(g_pIVideo, 0, 0, 0, y, color, buf, SCREEN_COLS);
    }
}

static void write_at(uint16_t x, uint16_t y, byte_t color, const char_t* s) {
    uint16_t n = str_len(s, (uint16_t)(SCREEN_COLS - x));
    if (g_pIVideo != 0 && n > 0) {
        g_pIVideo->pVTbl->WriteString(g_pIVideo, 0, 0, x, y, color, (char_t*)s, n);
    }
}

static void draw_header(uint8_t running, uint8_t next1, uint8_t next2) {
    char_t line0[SCREEN_COLS];
    char_t line1[SCREEN_COLS];
    uint16_t i;

    for (i = 0; i < SCREEN_COLS; ++i) {
        line0[i] = ' ';
        line1[i] = ' ';
    }

    {
        const char_t* p = "RUN: T";
        uint16_t n = str_len(p, SCREEN_COLS);
        for (i = 0; i < n && i < (SCREEN_COLS - 2); ++i) {
            line0[i] = p[i];
        }
        line0[i++] = (char_t)('0' + running);

        if (SPIN_X < SCREEN_COLS) {
            if (SPIN_X >= 2) {
                line0[SPIN_X - 2] = ' ';
                line0[SPIN_X - 1] = ' ';
            }
            line0[SPIN_X] = ' ';
        }
        line0[SCREEN_COLS - 1] = 0;
    }

    {
        const char_t* p = "QUEUE: ";
        uint16_t n = str_len(p, SCREEN_COLS);
        for (i = 0; i < n && i < SCREEN_COLS; ++i) {
            line1[i] = p[i];
        }

        if (next1 != 0 && (i + 2) < SCREEN_COLS) {
            line1[i++] = 'T';
            line1[i++] = (char_t)('0' + next1);
        }
        if (next2 != 0 && (i + 3) < SCREEN_COLS) {
            line1[i++] = ' ';
            line1[i++] = 'T';
            line1[i++] = (char_t)('0' + next2);
        }

        line1[SCREEN_COLS - 1] = 0;
    }

    write_line(0, CHARACTER_ATTRIBUTE_FORE_COLOR_WHITTE, line0);
    write_line(1, CHARACTER_ATTRIBUTE_FORE_COLOR_YELLOW, line1);
}



static void draw_task_row(uint8_t taskId, uint32_t step, uint32_t total) {
    char_t row[SCREEN_COLS];
    uint16_t i;
    uint16_t pos = 0;
    uint32_t filled;

    for (i = 0; i < SCREEN_COLS; ++i) {
        row[i] = ' ';
    }

    row[pos++] = 'T';
    row[pos++] = (char_t)('0' + taskId);
    row[pos++] = ':';
    row[pos++] = ' ';

    row[pos++] = '[';
    filled = (uint32_t)((uint64_t)step * BAR_LEN / (total ? total : 1));
    if (filled > BAR_LEN) filled = BAR_LEN;
    for (i = 0; i < BAR_LEN; ++i) {
        row[pos++] = (i < filled) ? '=' : '.';
    }
    row[pos++] = ']';
    row[pos++] = ' ';

    {
        char_t pct[8] = {0};
        uint32_t percent = (total == 0) ? 0 : (uint32_t)((uint64_t)step * 100 / total);
        if (percent > 100) percent = 100;
        pct[0] = (char_t)('0' + (percent / 100));
        pct[1] = (char_t)('0' + ((percent / 10) % 10));
        pct[2] = (char_t)('0' + (percent % 10));
        pct[3] = '%';
        pct[4] = 0;
        for (i = 0; i < 4 && (pos + i) < SCREEN_COLS; ++i) {
            row[pos + i] = pct[i];
        }
    }

    row[SCREEN_COLS - 1] = 0;
    write_line((uint16_t)(3 + (taskId - 1)), CHARACTER_ATTRIBUTE_FORE_COLOR_GREEN, row);
}

static void log_done(uint8_t taskId, uint64_t t_end) {
    char_t line[SCREEN_COLS];
    char_t num[24] = {0};
    uint16_t i = 0;
    uint16_t pos = 0;
    uint64_t rel = (g_t0 == 0) ? t_end : (t_end - g_t0);

    for (i = 0; i < SCREEN_COLS; ++i) {
        line[i] = ' ';
    }

    line[pos++] = 'T';
    line[pos++] = (char_t)('0' + taskId);
    line[pos++] = ' ';
    line[pos++] = 'd';
    line[pos++] = 'o';
    line[pos++] = 'n';
    line[pos++] = 'e';
    line[pos++] = ' ';
    line[pos++] = '@';
    line[pos++] = ' ';

    u64_to_dec(rel, num, sizeof(num));
    i = 0;
    while (num[i] != 0 && (pos + i) < (SCREEN_COLS - 4)) {
        line[pos + i] = num[i];
        i++;
    }
    pos = (uint16_t)(pos + i);
    line[pos++] = ' ';
    line[pos++] = 'u';
    line[pos++] = 's';
    line[SCREEN_COLS - 1] = 0;

    write_line((uint16_t)(7 + g_done_count), CHARACTER_ATTRIBUTE_FORE_COLOR_WHITTE, line);
    g_done_count++;
}

static void run_task(uint8_t taskId) {
    uint64_t start;
    uint64_t now;
    uint64_t end;
    uint32_t total;

    if (g_pISysTimer == 0) {
        return;
    }

    if (taskId == 1) draw_header(1, 2, 3);
    if (taskId == 2) draw_header(2, 3, 0);
    if (taskId == 3) draw_header(3, 0, 0);

    start = g_pISysTimer->pVTbl->get_SingleTimerCounter(g_pISysTimer);
    now = start;
    end = start + TASK_DUR_US;
    total = (uint32_t)(TASK_DUR_US / STEP_US);

    while (now <= end) {
        uint64_t elapsed = now - start;
        uint32_t step = (uint32_t)(elapsed / STEP_US);
        if (step > total) step = total;
        draw_task_row(taskId, step, total);
        now = g_pISysTimer->pVTbl->get_SingleTimerCounter(g_pISysTimer);
    }

    draw_task_row(taskId, total, total);
    log_done(taskId, g_pISysTimer->pVTbl->get_SingleTimerCounter(g_pISysTimer));
}

void TimerHandler(void) {
    if (g_pIMutex != 0) {
        g_pIMutex->pVTbl->Lock(g_pIMutex);
    }

    if (g_spin[0] == 0 || g_spin[0] == '\\') g_spin[0] = '|';
    else if (g_spin[0] == '|') g_spin[0] = '/';
    else if (g_spin[0] == '/') g_spin[0] = '-';
    else g_spin[0] = '\\';

    if (g_pIVideo != 0) {
        g_pIVideo->pVTbl->WriteString(g_pIVideo, 0, 0, SPIN_X, 0, CHARACTER_ATTRIBUTE_FORE_COLOR_WHITTE, g_spin, 1);
    }

    if (g_pIMutex != 0) {
        g_pIMutex->pVTbl->UnLock(g_pIMutex);
    }
}

void Task1(void) { run_task(1); }
void Task2(void) { run_task(2); }
void Task3(void) { run_task(3); }

int16_t EcoMain(IEcoUnknown* pIUnk) {
    int16_t result = -1;

    IEcoInterfaceBus1* pIBus = 0;
    IEcoMemoryManager1* pIMemMgr = 0;
    IEcoInterfaceBus1MemExt* pIMemExt = 0;
    IEcoVirtualMemory1* pIVrtMem = 0;

    IEcoTaskScheduler1* pIScheduler = 0;
    IEcoTask1* pITask1 = 0;
    IEcoTask1* pITask2 = 0;
    IEcoTask1* pITask3 = 0;


    IEcoVFB1* pIVFB = 0;
    ECO_VFB_1_SCREEN_MODE xScreenMode = {0};
    IEcoVBIOS1Video* pIVideo = 0;

    IEcoSystemTimer1* pISysTimer = 0;
    IEcoTimer1* pITimer = 0;

    result = GetIEcoComponentFactoryPtr_00000000000000000000000042757331->pVTbl->Alloc(
        GetIEcoComponentFactoryPtr_00000000000000000000000042757331, 0, 0, &IID_IEcoInterfaceBus1, (void **)&pIBus);
    if (result != 0 || pIBus == 0) {
        return result;
    }

    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoMemoryManager1,
        (IEcoUnknown*)GetIEcoComponentFactoryPtr_0000000000000000000000004D656D31);
    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoMemoryManager1Lab,
        (IEcoUnknown*)GetIEcoComponentFactoryPtr_81589BFED0B84B1194524BEE623E1838);

    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoIPCCMailbox1,
        (IEcoUnknown*)GetIEcoComponentFactoryPtr_F10BC39A4F2143CF8A1E104650A2C302);

    result = pIBus->pVTbl->QueryInterface(pIBus, &IID_IEcoInterfaceBus1MemExt, (void**)&pIMemExt);
    if (result == 0 && pIMemExt != 0) {
        pIMemExt->pVTbl->set_Manager(pIMemExt, &CID_EcoMemoryManager1);
        pIMemExt->pVTbl->set_ExpandPool(pIMemExt, 1);
    }

    pIBus->pVTbl->QueryComponent(pIBus, &CID_EcoMemoryManager1, 0, &IID_IEcoMemoryManager1, (void**) &pIMemMgr);
    if (pIMemMgr == 0) {
        goto Release;
    }
    pIMemMgr->pVTbl->Init(pIMemMgr, &__heap_start__, 0x080000);

    result = pIMemMgr->pVTbl->QueryInterface(pIMemMgr, &IID_IEcoVirtualMemory1, (void**)&pIVrtMem);
    if (result == 0 && pIVrtMem != 0) {
        pIVrtMem->pVTbl->Init(pIVrtMem);
    }

    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoTaskScheduler1Lab,
        (IEcoUnknown*)GetIEcoComponentFactoryPtr_902ABA722D34417BB714322CC761620F);
    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoTimer1,
        (IEcoUnknown*)GetIEcoComponentFactoryPtr_8DB93F3DF5B947D4A67F7C100B569723);
    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoVFB1,
        (IEcoUnknown*)GetIEcoComponentFactoryPtr_939B1DCDB6404F7D9C072291AF252188);
    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoMutex1Lab,
        (IEcoUnknown*)GetIEcoComponentFactoryPtr_2F48BBCBE4884CC08ECFC45990017215);
    result = pIBus->pVTbl->RegisterComponent(pIBus, &CID_EcoSemaphore1Lab,
        (IEcoUnknown*)GetIEcoComponentFactoryPtr_0741985B8FD0476C867CAE177CD26E7C);

    result = pIBus->pVTbl->QueryComponent(pIBus, &CID_EcoTaskScheduler1Lab, 0, &IID_IEcoTaskScheduler1, (void**) &pIScheduler);
    if (result != 0 || pIScheduler == 0) {
        goto Release;
    }

    pIScheduler->pVTbl->InitWith(pIScheduler, pIBus, &__heap_start__ + 0x090000, 0x080000);
    pIScheduler->pVTbl->NewTask(pIScheduler, Task1, 0, 0x100, &pITask1);
    pIScheduler->pVTbl->NewTask(pIScheduler, Task2, 0, 0x100, &pITask2);
    pIScheduler->pVTbl->NewTask(pIScheduler, Task3, 0, 0x100, &pITask3);

    result = pIBus->pVTbl->QueryComponent(pIBus, &CID_EcoMutex1Lab, 0, &IID_IEcoMutex1, (void**) &g_pIMutex);
    if (result != 0 || g_pIMutex == 0) {
        goto Release;
    }

    result = pIBus->pVTbl->QueryComponent(pIBus, &CID_EcoSemaphore1Lab, 0, &IID_IEcoSemaphore1, (void**) &g_pISemaphore);
    if (result != 0 || g_pISemaphore == 0) {
        goto Release;
    }

    result = pIBus->pVTbl->QueryComponent(pIBus, &CID_EcoTimer1, 0, &IID_IEcoSystemTimer1, (void**) &pISysTimer);
    if (result != 0 || pISysTimer == 0) {
        goto Release;
    }
    g_pISysTimer = pISysTimer;
    g_t0 = g_pISysTimer->pVTbl->get_SingleTimerCounter(g_pISysTimer);

    result = pISysTimer->pVTbl->QueryInterface(pISysTimer, &IID_IEcoTimer1, (void**)&pITimer);
    if (result != 0 || pITimer == 0) {
        goto Release;
    }
    pITimer->pVTbl->set_Interval(pITimer, 100000);
    pITimer->pVTbl->set_IrqHandler(pITimer, TimerHandler);
    pITimer->pVTbl->Start(pITimer);

    result = pIBus->pVTbl->QueryComponent(pIBus, &CID_EcoVFB1, 0, &IID_IEcoVFB1, (void**) &pIVFB);
    if (result != 0 || pIVFB == 0) {
        goto Release;
    }

    pIVFB->pVTbl->get_Mode(pIVFB, &xScreenMode);
    pIVFB->pVTbl->Create(pIVFB, 0, 0, xScreenMode.Width, xScreenMode.Height);
    result = pIVFB->pVTbl->QueryInterface(pIVFB, &IID_IEcoVBIOS1Video, (void**) &pIVideo);
    if (result != 0 || pIVideo == 0) {
        goto Release;
    }

    g_pIVideo = pIVideo;

    write_line(0, CHARACTER_ATTRIBUTE_FORE_COLOR_WHITTE, "");
    write_line(1, CHARACTER_ATTRIBUTE_FORE_COLOR_YELLOW, "");
    write_line(2, CHARACTER_ATTRIBUTE_FORE_COLOR_WHITTE, " ");
    write_line(6, CHARACTER_ATTRIBUTE_FORE_COLOR_WHITTE, "DONE LOG:");
    g_done_count = 0;

    draw_header(2, 3, 4);

    pIScheduler->pVTbl->Start(pIScheduler);

    while (1) {
        asm volatile ("NOP\n\t" ::: "memory");
    }

Release:
    if (pIBus != 0) {
        pIBus->pVTbl->Release(pIBus);
    }
    return result;
}
