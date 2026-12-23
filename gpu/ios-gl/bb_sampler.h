/* Which code keeps the processor busy while backboardd draws?  Every 40 ms, while pictures are being drawn, the
 * program counter and callers of each running thread go to its log ("[BBS]"), 500 lines at most. */
extern uint32_t mach_task_self_;
extern int task_threads(uint32_t, uint32_t **, uint32_t *);
extern int thread_info(uint32_t, uint32_t, void *, uint32_t *);
extern int thread_get_state(uint32_t, int, void *, uint32_t *);
extern int thread_suspend(uint32_t);
extern int thread_resume(uint32_t);
extern int vm_read_overwrite(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t *);
extern int vm_deallocate(uint32_t, uint32_t, uint32_t);
extern int mach_port_deallocate(uint32_t, uint32_t);
extern uint32_t mach_thread_self(void);
extern long _dyld_get_image_vmaddr_slide(uint32_t);
static volatile uint32_t bb_frames;

static void *bb_sampler(void *arg)
{
    uint32_t self = mach_thread_self(), last = bb_frames, left = 500, i, j;
    char b[400];
    int n = snprintf(b, sizeof(b), "[BBS] slide=0x%lx task_threads=0x%lx driver=0x%lx\n",
                     (unsigned long)_dyld_get_image_vmaddr_slide(0), (unsigned long)(uintptr_t)task_threads,
                     (unsigned long)(uintptr_t)bb_sampler);
    (void)arg;
    (void)write(2, b, (size_t)n);
    while (left) {
        uint32_t *list = 0, count = 0;
        usleep(40000);
        if (bb_frames == last)
            continue;
        last = bb_frames;
        if (task_threads(mach_task_self_, &list, &count))
            continue;
        for (i = 0; i < count; i++) {
            uint32_t st[17], fr[12], info[10], ic = 10, cnt = 17, k = 0, fp;
            int kr;
            if (left && list[i] != self && !thread_info(list[i], 3, info, &ic) && info[6] == 1 &&
                !thread_suspend(list[i])) {
                kr = thread_get_state(list[i], 1, st, &cnt);
                for (fp = kr ? 0 : st[7]; k < 12 && fp && !(fp & 3u);) {
                    uint32_t rec[2], got = 0;
                    if (vm_read_overwrite(mach_task_self_, fp, 8, (uint32_t)(uintptr_t)rec, &got) || got != 8)
                        break;
                    fr[k++] = rec[1];
                    if (rec[0] <= fp)
                        break;
                    fp = rec[0];
                }
                thread_resume(list[i]);     /* before anything that could need a lock this thread holds */
                if (!kr) {
                    n = snprintf(b, sizeof(b), "[BBS] %u pc=%x lr=%x fr", i, st[15], st[14]);
                    for (j = 0; j < k; j++)
                        n += snprintf(b + n, sizeof(b) - (size_t)n, " %x", fr[j]);
                    b[n++] = '\n';
                    (void)write(2, b, (size_t)n);
                    left--;
                }
            }
            mach_port_deallocate(mach_task_self_, list[i]);
        }
        vm_deallocate(mach_task_self_, (uint32_t)(uintptr_t)list, count * 4u);
    }
    return 0;
}
static void bb_sampler_start(void)
{
    static int started;
    pthread_t t;
    if (started)
        return;
    started = 1;
    if (!pthread_create(&t, NULL, bb_sampler, NULL))
        pthread_detach(t);
}
