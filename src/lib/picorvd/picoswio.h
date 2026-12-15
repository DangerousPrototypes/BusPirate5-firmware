/* Modified by: Bus Pirate project, 2026 */

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t reads;
    uint32_t writes;
} ch32vswio_stats_t;

void ch32vswio_reset(int pin, int dirpin);
bool ch32vswio_start(int pin, int dirpin);
uint32_t ch32vswio_get(uint32_t addr);
void ch32vswio_put(uint32_t addr, uint32_t data);
bool ch32vswio_get_ex(uint32_t addr, uint32_t* data);
bool ch32vswio_put_ex(uint32_t addr, uint32_t data);
void ch32vswio_cleanup(void);
void ch32vswio_get_stats(ch32vswio_stats_t* stats);