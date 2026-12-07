#ifndef BEEBS_SUPPORT_H
#define BEEBS_SUPPORT_H

#include <stdint.h>
#include <stddef.h>

#define BOARD_REPEAT_FACTOR 1
#define CALIB_SCALE 0
#define REPEAT_FACTOR 1

void initialise_board(void);
void initialise_benchmark(void);
int benchmark(void);
int verify_benchmark(int result);

void start_trigger(void);
void stop_trigger(void);
void reset_heap(void);

#endif // BEEBS_SUPPORT_H
