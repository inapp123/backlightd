#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include <libevdev/libevdev.h>
#include <linux/input-event-codes.h>

// 全局运行标志，处理信号优雅退出
static volatile sig_atomic_t g_should_run = 1;

static void handle_signal(int sig)
{
    (void)sig;
    g_should_run = 0;
}

static void print_usage(const char *prog)
{
    fprintf(stderr,
            "用法: %s [--device <设备路径>]\n"
            "说明: 监听键盘，按下数字 1 执行 brightness_up，按下数字 2 执行 brightness_down。\n"
            "选项:\n"
            "  --device <设备路径>  指定输入设备（例如 /dev/input/by-path/...-kbd）\n"
            "  -h, --help           显示本帮助\n",
            prog);
}

// 在 /dev/input/by-path 下寻找以 -kbd 结尾的设备（优先返回第一个）
static char *find_keyboard_device(void)
{
    const char *dirpath = "/dev/input/by-path";
    DIR *dir = opendir(dirpath);
    if (!dir) {
        fprintf(stderr, "无法打开目录 %s: %s\n", dirpath, strerror(errno));
        return NULL;
    }

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        // 跳过 . 和 ..
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        size_t len = strlen(entry->d_name);
        const char *suffix = "-kbd";
        size_t suffix_len = strlen(suffix);
        if (len >= suffix_len && strcmp(entry->d_name + (len - suffix_len), suffix) == 0) {
            // 构造完整路径
            size_t full_len = strlen(dirpath) + 1 + strlen(entry->d_name) + 1;
            char *fullpath = (char *)malloc(full_len);
            if (!fullpath) {
                fprintf(stderr, "内存分配失败\n");
                closedir(dir);
                return NULL;
            }
            snprintf(fullpath, full_len, "%s/%s", dirpath, entry->d_name);
            closedir(dir);
            return fullpath; // 返回符号链接路径直接打开即可
        }
    }

    closedir(dir);
    return NULL;
}

static int execute_command(const char *cmd)
{
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "fork 失败: %s\n", strerror(errno));
        return -1;
    }
    if (pid == 0) {
        // 子进程：不使用 shell，直接 execlp
        execlp(cmd, cmd, (char *)NULL);
        // 若执行到此处，说明 execlp 失败
        fprintf(stderr, "执行命令失败: %s: %s\n", cmd, strerror(errno));
        _exit(127);
    }
    // 父进程：不阻塞等待子进程
    return 0;
}

int main(int argc, char **argv)
{
    const char *device_path = NULL;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--device") == 0) {
            if (i + 1 < argc) {
                device_path = argv[++i];
            } else {
                fprintf(stderr, "缺少 --device 的参数值\n");
                return 2;
            }
        } else {
            fprintf(stderr, "未知参数: %s\n", argv[i]);
            print_usage(argv[0]);
            return 2;
        }
    }

    // 设置信号处理，支持 Ctrl-C 优雅退出
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    char *auto_found = NULL;
    if (!device_path) {
        auto_found = find_keyboard_device();
        if (!auto_found) {
            fprintf(stderr, "未能自动找到键盘设备，请使用 --device 指定设备路径。\n");
            return 1;
        }
        device_path = auto_found;
    }

    // 以非阻塞方式打开输入设备
    int fd = open(device_path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "无法打开设备 %s: %s\n", device_path, strerror(errno));
        free(auto_found);
        return 1;
    }

    struct libevdev *dev = NULL;
    int rc = libevdev_new_from_fd(fd, &dev);
    if (rc < 0) {
        fprintf(stderr, "libevdev 初始化失败: %s\n", strerror(-rc));
        close(fd);
        free(auto_found);
        return 1;
    }

    printf("已打开输入设备: %s\n", libevdev_get_name(dev));
    printf("正在监听: 按下 '1' -> brightness_up；按下 '2' -> brightness_down\n");
    fflush(stdout);

    // 事件循环
    while (g_should_run) {
        struct input_event ev;
        rc = libevdev_next_event(dev, LIBEVDEV_READ_FLAG_NORMAL, &ev);
        if (rc == 0) {
            if (ev.type == EV_KEY && ev.value == 1) { // 1 表示按下
                if (ev.code == KEY_1) {
                    printf("检测到按键 '1' 按下，执行 brightness_up\n");
                    fflush(stdout);
                    execute_command("brightness_up");
                } else if (ev.code == KEY_2) {
                    printf("检测到按键 '2' 按下，执行 brightness_down\n");
                    fflush(stdout);
                    execute_command("brightness_down");
                } else if (ev.code == KEY_6) {
                    printf("检测到按键 '2' 按下，执行 reboot\n");
                    fflush(stdout);
                    execute_command("reboot");
                }
            }
        } else if (rc == -EAGAIN) {
            // 当前无事件，稍作等待以避免忙等
            usleep(100000);
        } else if (rc == LIBEVDEV_READ_STATUS_SYNC || rc == LIBEVDEV_READ_STATUS_SUCCESS) {
            // 其他状态暂不特殊处理
            continue;
        } else {
            // 发生严重错误，退出
            fprintf(stderr, "读取事件失败或设备不可用: rc=%d\n", rc);
            break;
        }
    }

    libevdev_free(dev);
    close(fd);
    free(auto_found);

    printf("已退出监听。\n");
    return 0;
}


