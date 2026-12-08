#include "console.h"
#include "drivers/graphics/vga.h"
#include "drivers/graphics.h"
#include "drivers/keyboard.h"
#include "drivers/mouse.h"
#include "drivers/sb16.h"
#include "mem/early_alloc.h"
#include "irq/io.h"
#include "mem/pmm.h"
#include "mem/paging.h"
#include "mem/heap.h"
#include "task/timer.h"
#include "task/task.h"
#include "rtc.h"
#include "syscall.h"
#include "drivers/ata.h"
#include "drivers/ahci.h"
#include "drivers/usb.h"
#include "drivers/block.h"
#include "drivers/fdc.h"
#include "drivers/fat32.h"
#include "arch/gdt.h"
#include "arch/multiboot.h"
#include "arch/vbe_bios.h"
#include "win/window.h"
#include "win/theme.h"

extern void idt_init(void);
extern void pic_remap(void);
extern void shell_init(void);
extern void shell_run(void);
extern uint8_t __kernel_end;
extern uint32_t multiboot_info_ptr;

uint32_t boot_device = 0xFFFFFFFF;

static int has_system_shell(void) {
    fat32_dirent_t entry;
    return fat32_stat("C:/SHELL.ELF", &entry) == 0 &&
           !entry.is_directory && entry.size != 0;
}

static void boot_sequence(void) {
    multiboot_info_t *mbi = (multiboot_info_t*)(uintptr_t)multiboot_info_ptr;
    gfx_set_boot_framebuffer(mbi);
    if (!gfx_has_boot_framebuffer()) gfx_disable_boot_framebuffer();
    vga_use_as_console();
    vga_reset_textmode();

    if (mbi && (mbi->flags & MULTIBOOT_INFO_FLAG_BOOTDEV)) {
        boot_device = mbi->boot_device;
    }
        
    idt_init();
    pic_remap();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] IDT & PIC\n");

    keyboard_init();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] Keyboard\n");

    mouse_init();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] Mouse\n");

    sb16_init();
    printf("[");
    if (sb16_detected()) {
        vga_set_color(0, 10);
        printf(" OK ");
    } else {
        vga_set_color(0, 8);
        printf("NONE");
    }
    vga_set_color(0, 7);
    printf("] SoundBlaster 16\n");

    timer_init(100);
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] Timer\n");
    
    if (mm_early_init((uintptr_t)&__kernel_end, mbi) != 0) {
        printf("[FAIL] No usable memory for early allocations\n");
        for (;;) __asm__ volatile ("hlt");
    }
    pmm_init_from_multiboot((uint32_t)multiboot_info_ptr);
    if (!pmm_ready()) {
        printf("[FAIL] Physical memory manager could not be initialised\n");
        for (;;) __asm__ volatile ("hlt");
    }
    int vbe_ready = vbe_bios_init() == 0;
    
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] Memory manager\n");
    if (!vbe_ready)
        printf("[SKIP] VBE low-memory reservation unavailable\n");
    
    __asm__ volatile ("cli");
    
    uintptr_t kernel_end = (uintptr_t)&__kernel_end;
    uintptr_t map_upto = (kernel_end + 0xFFF) & ~((uintptr_t)0xFFF);
    map_upto += 16 * 1024 * 1024;
    uintptr_t memory_top = pmm_total_frames() * PAGE_SIZE;
    if (map_upto > memory_top) map_upto = memory_top;
    
    if (paging_identity_enable(map_upto) != 0) {
        printf("\r[");
        vga_set_color(0, 12);
        printf("FAIL");
        vga_set_color(0, 7);
        printf("] Paging error         \n");
        for (;;) __asm__ volatile ("hlt");
    }

    if (gfx_has_boot_framebuffer() && gfx_map_boot_framebuffer() != 0) {
        gfx_disable_boot_framebuffer();
        vga_use_as_console();
        printf("Framebuffer mapping failed; using VGA text mode\n");
    }
    
    pmm_identity_map_bitmap();    
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] Paging\n");

    block_init();
    uint32_t storage_count = block_device_count();
    fdc_init();
    printf("[");
    if (block_device_count() > storage_count) {
        vga_set_color(0, 10);
        printf(" OK ");
    } else {
        vga_set_color(0, 8);
        printf("NONE");
    }
    vga_set_color(0, 7);
    printf("] Floppy drives\n");

    usb_init();
    printf("[");
    if (usb_ready()) {
        vga_set_color(0, 10);
        printf(" OK ");
    } else {
        vga_set_color(0, 8);
        printf("NONE");
    }
    vga_set_color(0, 7);
    printf("] USB storage\n");

    gdt_init();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] GDT\n");

    heap_init();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] Heap\n");
    
    rtc_init();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] RTC\n");

    ata_init();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] ATA driver\n");

    ahci_init();
    printf("[");
    if (ahci_ready()) {
        vga_set_color(0, 10);
        printf(" OK ");
    } else {
        vga_set_color(0, 8);
        printf("NONE");
    }
    vga_set_color(0, 7);
    printf("] AHCI/SATA");
    if (!ahci_ready()) {
        printf(" (");
        printf("%s", ahci_status());
        printf(")");
    }
    printf("\n");

    fat32_init();

    tasking_init();
    syscall_init();
    timer_enable_scheduling();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] Multitasking\n");

    (void)ata_identify();
    for (uint32_t i = 0; i < block_device_count(); i++) {
        block_device_t *device = block_device_at(i);
        if (!device || !(device->flags & BLOCK_FLAG_FLOPPY))
            continue;
        uint8_t letter = device->name[2] == '0' ? 'A' :
                         device->name[2] == '1' ? 'B' : 0;
        if (!letter) continue;
        fat32_bind_removable(letter, device);
        if (fat32_mount_auto_device(letter, device) == 0)
            printf("[ OK ] Mounted floppy %c from %s\n", letter,
                   device->name);
    }

    block_device_t *system_device = 0;
    for (uint32_t pass = 0; pass < 2 && !system_device; pass++) {
        for (uint32_t i = 0; i < block_device_count(); i++) {
            block_device_t *device = block_device_at(i);
            if (!device || (device->flags & BLOCK_FLAG_FLOPPY))
                continue;
            int optical = (device->flags & BLOCK_FLAG_OPTICAL) != 0;
            if (optical != (pass != 0))
                continue;
            if (fat32_mount_auto_device('C', device) == 0) {
                if (has_system_shell()) {
                    system_device = device;
                    printf("[ OK ] Mounted drive C from %s\n", device->name);
                    break;
                }
                (void)fat32_unmount_drive('C');
            }
        }
    }

    if (!system_device) {
        printf("[");
        vga_set_color(0, 12);
        printf("FAIL");
        vga_set_color(0, 7);
        printf("] Could not mount drive C                    \n");
        for (;;) __asm__ volatile ("hlt");
    }

    uint8_t next_letter = 'D';
    for (uint32_t i = 0; i < block_device_count() && next_letter <= 'Z'; i++) {
        block_device_t *device = block_device_at(i);
        if (!device || device == system_device ||
            (device->flags & BLOCK_FLAG_FLOPPY))
            continue;
        int optical = (device->flags & BLOCK_FLAG_OPTICAL) != 0;
        if (optical)
            fat32_bind_removable(next_letter, device);
        if (fat32_mount_auto_device(next_letter, device) == 0) {
            printf("[ OK ] Mounted drive %c from %s\n", next_letter,
                   device->name);
            next_letter++;
        } else if (optical) {
            next_letter++;
        }
    }

    win_init_fonts();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] Fonts\n");

    theme_init();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] Theme\n");

    load_system_config();
    printf("[ ");
    vga_set_color(0, 10);
    printf("OK");
    vga_set_color(0, 7);
    printf(" ] System config\n");

    printf("\n");
    __asm__ volatile ("sti");
}

void kmain(void) {
    boot_sequence();
    shell_init();
    
    for (;;) __asm__ volatile ("hlt");
}
