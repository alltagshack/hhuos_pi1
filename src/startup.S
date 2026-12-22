/*
 * Boot entry and IRQ entry for the Raspberry Pi 1 (ARM1176JZF-S, ARMv6).
 *
 * IRQ entry design:
 *   - The IRQ mode stack is banked and must not be used for the thread context.
 *   - SRSDB stores LR_irq and SPSR_irq on the SVC stack of the interrupted
 *     thread. After switching to SVC mode, the complete register context is
 *     pushed there as well.
 *   - The scheduler therefore only has to save and restore one stack pointer
 *     per thread; the saved pointer addresses the full context frame.
 *   - C code runs on a separate IRQ stack.
 */

.section ".text.boot"
.global _start

_start:
    ldr pc, reset_handler
    ldr pc, undefined_handler
    ldr pc, software_handler
    ldr pc, prefetch_handler
    ldr pc, data_handler
    ldr pc, unused_handler
    ldr pc, irq_handler
    ldr pc, fiq_handler

reset_handler:      .word _reset
undefined_handler:  .word _reset
software_handler:   .word _reset
prefetch_handler:   .word _reset
data_handler:       .word _reset
unused_handler:     .word _reset
irq_handler:        .word interrupt_vector
fiq_handler:        .word _reset

_reset:
    /* Install the exception vector table at address 0x0000. */
    ldr     r0, =_start
    mov     r1, #0
    ldmia   r0!, {r2-r9}
    stmia   r1!, {r2-r9}
    ldmia   r0!, {r2-r9}
    stmia   r1!, {r2-r9}

    /* Zero the .bss section (includes the stacks). */
    ldr     r0, =__bss_start
    ldr     r1, =__bss_end
    mov     r2, #0
1:
    cmp     r0, r1
    strlo   r2, [r0], #4
    blo     1b

    /* Use the boot stack from .bss. */
    ldr     sp, =boot_stack_top

    /* Run the C++ global constructors (.init_array). */
    ldr     r4, =__init_array_start
    ldr     r5, =__init_array_end
3:
    cmp     r4, r5
    bhs     4f
    ldr     r6, [r4], #4
    blx     r6
    b       3b
4:

    bl      kernel_main

_halt:
    wfi
    b       _halt

interrupt_vector:
    sub     lr, lr, #4
    srsdb   sp!, #0x13          /* LR_irq + SPSR_irq -> SVC stack of the thread */
    cpsid   if, #0x13          /* switch to SVC mode */
    push    {r0-r12, lr}       /* full thread context */
    mov     r0, sp             /* hand the context pointer to the scheduler */
    ldr     sp, =irq_stack_top
    bl      irq_dispatch
    mov     sp, r0             /* switch to the next thread context */
    pop     {r0-r12, lr}
    rfeia   sp!                /* restore PC and CPSR */

.section ".bss"
.align 3
boot_stack_bottom:
    .space 16384
boot_stack_top:

.align 3
irq_stack_bottom:
    .space 8192
irq_stack_top:
