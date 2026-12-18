#include "pandamartvicenet.cpp"
#include <unistd.h>
static void hlog(void*, vise_log_level_t, vise_str_view_t m) { fprintf(stderr, "[vise] %.*s\n", (int)m.len, m.data); }
int main(int argc, char** argv) {
    vise_host_api_v1 h;
    memset(&h, 0, sizeof h);
    h.size = sizeof h; h.abi_major = VISE_ABI_MAJOR; h.abi_minor = VISE_ABI_MINOR; h.log = hlog;
    vise_plugin_info_v1 info;
    if (vise_plugin_init(&h, &info) != VISE_OK) return 1;
    sleep(argc > 1 ? atoi(argv[1]) : 20);
    vise_plugin_shutdown(&h);
    sleep(1);
    return 0;
}
