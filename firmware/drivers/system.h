#ifndef HP_SYSTEM_H
#define HP_SYSTEM_H
void hp_system_clock_init(void);
void hp_systick_init(void);
void hp_enter_system_dfu(void); /* jump to STM32 ROM DFU bootloader (no BOOT button) */
#endif
