/* Host test for the graphics chip check in tools/xnushim_j3/gpu.c. */
#define J3_HOST_TEST
#include "../tools/xnushim_j3/gpu.c"
#include <stdio.h>
int main(void)
{
    uint32_t ok[] = {0xcd070101, 0xcd070101}, one[] = {0xcd070101, 0}, none[] = {0xffffffff, 0xffffffff};
    if (j3_gpu_id_check(0x0b070101, ok) || j3_gpu_id_check(0x0b070101, one) != 4 ||
        j3_gpu_id_check(0, ok) != 1 || j3_gpu_id_check(0xffffffff, none) != 7) { puts("FAIL"); return 1; }
    puts("gpu id OK");
    return 0;
}
