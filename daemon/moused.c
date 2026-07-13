#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <string.h>
#include <time.h>
#include <sys/ioctl.h>

#define INPUT "/dev/input/event0"

/* Bỏ qua nhiễu/rung nhỏ quanh vị trí giữa của stick (0-127) */
#define DEADZONE        12

/* Tần số cập nhật chuột (ms) */
#define MOVE_INTERVAL_MS 10

volatile double current_max_speed = 15.0;

int mouse_enable = 0;
long mode_press_time = 0;

int input_fd = -1;
int mouse_fd = -1;

volatile int raw_x = 128;
volatile int raw_y = 128;

pthread_mutex_t stick_lock = PTHREAD_MUTEX_INITIALIZER;

void emit(int fd, int type, int code, int val)
{
    struct input_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    ev.code = code;
    ev.value = val;
    write(fd, &ev, sizeof(ev));
}

long ms()
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void set_grab(int fd, int grab)
{
    if(ioctl(fd, EVIOCGRAB, grab) < 0)
    {
        perror("EVIOCGRAB");
    }
}

int create_mouse()
{
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if(fd < 0)
    {
        perror("open uinput");
        return -1;
    }

    /* CHI dang ky dung cac phim thuc su dung, KHONG dang ky toan bo
       KEY_MAX. Neu dang ky het dai phim chu/so, Android se nhan dien
       thiet bi la "ban phim vat ly" (hardware keyboard) va tu dong
       an ban phim ao (IME) di, dan den khong go duoc chu. */
    ioctl(fd, UI_SET_EVBIT, EV_KEY);

    ioctl(fd, UI_SET_KEYBIT, BTN_LEFT);
    ioctl(fd, UI_SET_KEYBIT, BTN_RIGHT);

    ioctl(fd, UI_SET_KEYBIT, KEY_UP);
    ioctl(fd, UI_SET_KEYBIT, KEY_DOWN);
    ioctl(fd, UI_SET_KEYBIT, KEY_LEFT);
    ioctl(fd, UI_SET_KEYBIT, KEY_RIGHT);

    ioctl(fd, UI_SET_KEYBIT, KEY_ENTER);
    ioctl(fd, UI_SET_KEYBIT, KEY_BACK);
    ioctl(fd, UI_SET_KEYBIT, KEY_MENU);
    ioctl(fd, UI_SET_KEYBIT, KEY_HOMEPAGE);
    ioctl(fd, UI_SET_KEYBIT, KEY_HOME);

    /* Phim he thong (khong phai phim chu, khong anh huong phan loai
       "ban phim vat ly") -> can dang ky de forward khi mouse mode dang
       grab doc quyen input goc. */
    ioctl(fd, UI_SET_KEYBIT, KEY_VOLUMEUP);
    ioctl(fd, UI_SET_KEYBIT, KEY_VOLUMEDOWN);
    ioctl(fd, UI_SET_KEYBIT, KEY_MUTE);
    ioctl(fd, UI_SET_KEYBIT, KEY_POWER);

    ioctl(fd, UI_SET_EVBIT, EV_REL);
    ioctl(fd, UI_SET_RELBIT, REL_X);
    ioctl(fd, UI_SET_RELBIT, REL_Y);
    ioctl(fd, UI_SET_RELBIT, REL_WHEEL);

    struct uinput_user_dev uidev;
    memset(&uidev, 0, sizeof(uidev));
    snprintf(uidev.name, UINPUT_MAX_NAME_SIZE, "PS202 Virtual Mouse");
    //uidev.id.bustype = BUS_USB;
    uidev.id.bustype = BUS_VIRTUAL;
    uidev.id.vendor  = 0x1234;
    uidev.id.product = 0x5678;
    uidev.id.version = 1;

    write(fd, &uidev, sizeof(uidev));

    if(ioctl(fd, UI_DEV_CREATE) < 0)
    {
        perror("UI_DEV_CREATE");
        close(fd);
        return -1;
    }

    sleep(1);
    printf("Virtual device created\n");
    return fd;
}

void* move_thread(void *arg)
{
    double accum_x = 0.0;
    double accum_y = 0.0;

    while(1)
    {
        usleep(MOVE_INTERVAL_MS * 1000);

        if(!mouse_enable)
        {
            accum_x = 0.0;
            accum_y = 0.0;
            continue;
        }

        int rx, ry;
        pthread_mutex_lock(&stick_lock);
        rx = raw_x;
        ry = raw_y;
        double max_spd = current_max_speed;
        pthread_mutex_unlock(&stick_lock);

        int dx_raw = rx - 128;
        int dy_raw = ry - 128;

        if(dx_raw > -DEADZONE && dx_raw < DEADZONE) dx_raw = 0;
        if(dy_raw > -DEADZONE && dy_raw < DEADZONE) dy_raw = 0;

        if(dx_raw == 0 && dy_raw == 0)
        {
            accum_x = 0.0;
            accum_y = 0.0;
            continue;
        }

        double nx = dx_raw / 128.0;
        double ny = dy_raw / 128.0;

        if(nx > 1.0) nx = 1.0;
        if(nx < -1.0) nx = -1.0;
        if(ny > 1.0) ny = 1.0;
        if(ny < -1.0) ny = -1.0;

        double speed_x = (nx < 0 ? -1.0 : 1.0) * nx * nx * max_spd;
        double speed_y = (ny < 0 ? -1.0 : 1.0) * ny * ny * max_spd;

        accum_x += speed_x;
        accum_y += speed_y;

        int move_x = (int)accum_x;
        int move_y = (int)accum_y;

        accum_x -= move_x;
        accum_y -= move_y;

        if(move_x || move_y)
        {
            emit(mouse_fd, EV_REL, REL_X, move_x);
            emit(mouse_fd, EV_REL, REL_Y, move_y);
            emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
        }
    }
    return NULL;
}

int main()
{
    setbuf(stdout, NULL);

    input_fd = open(INPUT, O_RDONLY);
    if(input_fd < 0)
    {
        perror("input");
        return 1;
    }

    mouse_fd = create_mouse();
    if(mouse_fd < 0) return 1;

    pthread_t tid;
    pthread_create(&tid, NULL, move_thread, NULL);

    struct input_event ev;

    int hat_x = 0, hat_y = 0;
    int left_joy_x = 128, left_joy_y = 128;
    int state_left = 0, state_right = 0, state_up = 0, state_down = 0;

    while(1)
    {
        if(read(input_fd, &ev, sizeof(ev)) != sizeof(ev))
            continue;

        if(ev.type == EV_KEY)
        {
            if(ev.code == BTN_MODE)
            {
                if(ev.value == 1) mode_press_time = ms();
                else if(ev.value == 0)
                {
                    long hold = ms() - mode_press_time;
                    if(hold >= 1000)
                    {
                        mouse_enable = !mouse_enable;
                        set_grab(input_fd, mouse_enable);
                    }
                }
            }
            else if(mouse_enable)
            {
                switch(ev.code)
                {
                    case BTN_TL2:
                        emit(mouse_fd, EV_KEY, BTN_LEFT, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;
                    case BTN_TR2:
                        emit(mouse_fd, EV_KEY, BTN_RIGHT, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;

                    case BTN_A:
                        emit(mouse_fd, EV_KEY, KEY_ENTER, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;
                    case BTN_B:
                        emit(mouse_fd, EV_KEY, KEY_BACK, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;
                    case BTN_X:
                        emit(mouse_fd, EV_KEY, KEY_MENU, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;
                    case BTN_Y:
                        emit(mouse_fd, EV_KEY, KEY_HOMEPAGE, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;

                    case BTN_TL:
                        if(ev.value) {
                            emit(mouse_fd, EV_REL, REL_WHEEL, 1);
                            emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        }
                        break;
                    case BTN_TR:
                        if(ev.value) {
                            emit(mouse_fd, EV_REL, REL_WHEEL, -1);
                            emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        }
                        break;

                    case BTN_SELECT:
                        if(ev.value == 1) {
                            pthread_mutex_lock(&stick_lock);
                            current_max_speed -= 2.0;
                            if(current_max_speed < 2.0) current_max_speed = 2.0;
                            double spd = current_max_speed;
                            pthread_mutex_unlock(&stick_lock);
                            
                            char msg[64];
                            snprintf(msg, sizeof(msg), "Speed: %.1f", spd);
                        }
                        break;
                    case BTN_START:
                        if(ev.value == 1) {
                            pthread_mutex_lock(&stick_lock);
                            current_max_speed += 2.0;
                            if(current_max_speed > 40.0) current_max_speed = 40.0;
                            double spd = current_max_speed;
                            pthread_mutex_unlock(&stick_lock);
                            
                            char msg[64];
                            snprintf(msg, sizeof(msg), "Speed: %.1f", spd);
                        }
                        break;
                    
                    case BTN_DPAD_UP:
                        emit(mouse_fd, EV_KEY, KEY_UP, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;
                    case BTN_DPAD_DOWN:
                        emit(mouse_fd, EV_KEY, KEY_DOWN, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;
                    case BTN_DPAD_LEFT:
                        emit(mouse_fd, EV_KEY, KEY_LEFT, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;
                    case BTN_DPAD_RIGHT:
                        emit(mouse_fd, EV_KEY, KEY_RIGHT, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;

                    /* Tay cam nay gui D-Pad truc tiep bang KEY_UP/DOWN/
                       LEFT/RIGHT (xac nhan qua getevent -l), khong phai
                       BTN_DPAD_*. Forward thang nguyen ma phim. */
                    case KEY_UP:
                    case KEY_DOWN:
                    case KEY_LEFT:
                    case KEY_RIGHT:
                        emit(mouse_fd, EV_KEY, ev.code, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;

                    /* Phim He thong: forward nguyen ma phim, vi day la
                       nhung phim dieu khien (khong phai phim chu) da
                       duoc dang ky rieng trong create_mouse(), nen
                       khong anh huong toi viec bi nhan nham la ban
                       phim vat ly. */
                    case KEY_HOME:
                    case KEY_HOMEPAGE:
                    case KEY_VOLUMEUP:
                    case KEY_VOLUMEDOWN:
                    case KEY_MUTE:
                    case KEY_POWER:
                        emit(mouse_fd, EV_KEY, ev.code, ev.value);
                        emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
                        break;

                    default:
                        /* Cac nut khac khong duoc map -> bo qua.
                           Khong forward nguyen mac dinh nua vi mo rong
                           dai phim se lam Android lai nhan nham thanh
                           ban phim vat ly. */
                        break;
                }
            }
        }

        if(mouse_enable && ev.type == EV_ABS)
        {
            if(ev.code == ABS_Z || ev.code == ABS_RX)
            {
                pthread_mutex_lock(&stick_lock);
                raw_x = ev.value;
                pthread_mutex_unlock(&stick_lock);
            }
            if(ev.code == ABS_RZ || ev.code == ABS_RY)
            {
                pthread_mutex_lock(&stick_lock);
                raw_y = ev.value;
                pthread_mutex_unlock(&stick_lock);
            }

            if(ev.code == ABS_HAT0X) hat_x = ev.value;
            if(ev.code == ABS_HAT0Y) hat_y = ev.value;
            if(ev.code == ABS_X) left_joy_x = ev.value;
            if(ev.code == ABS_Y) left_joy_y = ev.value;

            if(ev.code == ABS_HAT0X || ev.code == ABS_X)
            {
                int new_left = (hat_x == -1) || (left_joy_x < 64);
                int new_right = (hat_x == 1) || (left_joy_x > 192);

                if(new_left != state_left) {
                    state_left = new_left;
                    emit(mouse_fd, EV_KEY, KEY_LEFT, state_left);
                }
                if(new_right != state_right) {
                    state_right = new_right;
                    emit(mouse_fd, EV_KEY, KEY_RIGHT, state_right);
                }
                emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
            }

            if(ev.code == ABS_HAT0Y || ev.code == ABS_Y)
            {
                int new_up = (hat_y == -1) || (left_joy_y < 64);
                int new_down = (hat_y == 1) || (left_joy_y > 192);

                if(new_up != state_up) {
                    state_up = new_up;
                    emit(mouse_fd, EV_KEY, KEY_UP, state_up);
                }
                if(new_down != state_down) {
                    state_down = new_down;
                    emit(mouse_fd, EV_KEY, KEY_DOWN, state_down);
                }
                emit(mouse_fd, EV_SYN, SYN_REPORT, 0);
            }
        }
    }
    return 0;
}
