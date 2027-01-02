/*
 * Boot entry and exception vectors for the Raspberry Pi 1
 * (ARM1176JZF-S, ARMv6).
 *
 * Context switch design:
 *   - The mode stacks (IRQ, SVC, ...) are banked and must not be used
 *     for the thread context.
 *   - SRSDB stores LR and SPSR on the SVC stack of the interrupted
 *     thread. After switching to SVC mode the complete register context
 *     is pushed there as well.
 *   - The dispatcher therefore only works with one pointer per thread
 *     (OS::context); the saved pointer addresses the full frame.
 *   - C code runs on a separate exception stack.
 *
 * Frame layout (16 words, 8 byte aligned):
 *   [0..12] r0..r12   [13] lr   [14] return address   [15] SPSR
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
software_handler:   .word software_vector
prefetch_handler:   .word prefetch_vector
data_handler:       .word data_vector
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

    /*
     * Stage 1 of the boot LED: the vector table, .bss and the stack
     * are ready.  The pulse is deliberately long (1.5 s) so it can be
     * seen by eye.  See devices/ActLed.hpp.
     */
    ldr     r0, =1500
    bl      actLedPulse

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

/*
 * IRQ entry: save the context of the interrupted thread on its own
 * SVC stack and hand it over to the dispatcher.
 */
interrupt_vector:
    sub     lr, lr, #4
    srsdb   sp!, #0x13          /* LR_irq + SPSR_irq -> SVC stack of the thread */
    cpsid   if, #0x13           /* switch to SVC mode */
    push    {r0-r12, lr}        /* full thread context */
    mov     r0, sp              /* hand the context pointer to the dispatcher */
    ldr     sp, =exception_stack_top
    bl      irq_dispatch
    mov     sp, r0              /* switch to the next thread context */
    pop     {r0-r12, lr}
    rfeia   sp!                 /* restore PC and CPSR */

/*
 * Software interrupt (calls): same frame as the IRQ entry. LR_svc is
 * already the return address, so there is no -4 adjustment.
 */
software_vector:
    srsdb   sp!, #0x13
    cpsid   if, #0x13
    push    {r0-r12, lr}
    mov     r0, sp
    ldr     sp, =exception_stack_top
    bl      svc_dispatch
    mov     sp, r0
    pop     {r0-r12, lr}
    rfeia   sp!

/*
 * Abort handlers: the full context of the faulting code is saved on its
 * stack (like the other exceptions), the abort status registers are read
 * here and the bluescreen is shown. It may return (command q/n/t), then
 * the context is restored and execution resumes.
 */
prefetch_vector:
    srsdb   sp!, #0x13          /* LR_abt (fault+8) + SPSR_abt -> SVC stack */
    cpsid   if, #0x13
    push    {r0-r12, lr}        /* full context of the faulting code */
    mov     r0, sp
    mov     r1, #4              /* Bluescreen::PREFETCH_ABORT */
    mrc     p15, 0, r2, c6, c0, 2   /* IFAR: faulting instruction */
    mrc     p15, 0, r3, c5, c0, 1   /* IFSR: abort status */
    ldr     sp, =exception_stack_top
    bl      abort_dispatch
    mov     sp, r0
    pop     {r0-r12, lr}
    rfeia   sp!

data_vector:
    srsdb   sp!, #0x13          /* LR_abt (fault+8) + SPSR_abt -> SVC stack */
    cpsid   if, #0x13
    push    {r0-r12, lr}        /* full context of the faulting code */
    mov     r0, sp
    mov     r1, #5              /* Bluescreen::DATA_ABORT */
    mrc     p15, 0, r2, c6, c0, 0   /* DFAR: faulting address */
    mrc     p15, 0, r3, c5, c0, 0   /* DFSR: abort status */
    ldr     sp, =exception_stack_top
    bl      abort_dispatch
    mov     sp, r0
    pop     {r0-r12, lr}
    rfeia   sp!

.section ".bss"
.align 3
boot_stack_bottom:
    .space 16384
boot_stack_top:

.align 3
exception_stack_bottom:
    .space 8192
exception_stack_top:
