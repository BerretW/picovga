#ifndef TEST_PICO_CRITICAL_SECTION_H
#define TEST_PICO_CRITICAL_SECTION_H

typedef struct { int unused; } critical_section_t;
static inline void critical_section_init(critical_section_t *lock) { (void)lock; }
static inline void critical_section_enter_blocking(critical_section_t *lock) { (void)lock; }
static inline void critical_section_exit(critical_section_t *lock) { (void)lock; }

#endif
