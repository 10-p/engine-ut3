// upad: a virtual game pad with rumble (Linux uinput), driven by lines on standard input; what the game asks of
// its motors is printed. It looks like a wired Xbox 360 pad, which SDL knows. For trying the SDL client's pads
// and their force feedback without a pad in hand.
//
//   cc -O1 -o upad upad.c
//   lines:  down <button> / up <button>   a, b, x, y, lb, rb, back, start, ls, rs
//           trigger <left|right> <0..255>
//           stick <left|right> <x> <y>    -32768..32767
//           sleep <milliseconds>
//   output: "<seconds> rumble strong <0..65535> weak <0..65535>" whenever an effect is played, "<seconds> rumble
//           stop" when one ends; the seconds count from the pad's start.
// Needs write access to /dev/uinput.
#include <fcntl.h>
#include <linux/uinput.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static int Pad = -1;
static struct ff_effect Effects[16];

static void Emit(int Type, int Code, int Value)
{
	struct input_event Event;
	memset(&Event, 0, sizeof(Event));
	Event.type = Type; Event.code = Code; Event.value = Value;
	if (write(Pad, &Event, sizeof(Event)) != sizeof(Event)) { perror("write"); }
}

static int Button(const char* Name)
{
	static const struct { const char* Name; int Code; } Buttons[] = {
		{"a", BTN_A}, {"b", BTN_B}, {"x", BTN_X}, {"y", BTN_Y}, {"lb", BTN_TL}, {"rb", BTN_TR},
		{"back", BTN_SELECT}, {"start", BTN_START}, {"ls", BTN_THUMBL}, {"rs", BTN_THUMBR} };
	for (unsigned i = 0; i < sizeof(Buttons) / sizeof(Buttons[0]); i++) if (!strcmp(Name, Buttons[i].Name)) return Buttons[i].Code;
	return -1;
}

// What the kernel passes on from the game: an effect is uploaded (its levels), played, stopped, erased.
static double Now(void)
{
	struct timespec Time;
	clock_gettime(CLOCK_MONOTONIC, &Time);
	return Time.tv_sec + Time.tv_nsec * 1e-9;
}

static void Drain(int WaitMs)
{
	static double Start;
	if (!Start) Start = Now();
	const double End = Now() + WaitMs * 0.001;
	for (;;)
	{
		const double Left = End - Now();
		struct pollfd Poll = { Pad, POLLIN, 0 };
		if (poll(&Poll, 1, Left > 0 ? (int)(Left * 1000 + 1) : 0) <= 0) { if (End - Now() <= 0) return; continue; }
		struct input_event Event;
		if (read(Pad, &Event, sizeof(Event)) != sizeof(Event)) { if (End - Now() <= 0) return; usleep(1000); continue; }
		if (Event.type == EV_UINPUT && Event.code == UI_FF_UPLOAD)
		{
			struct uinput_ff_upload Upload;
			memset(&Upload, 0, sizeof(Upload)); Upload.request_id = Event.value;
			ioctl(Pad, UI_BEGIN_FF_UPLOAD, &Upload);
			if (Upload.effect.id >= 0 && Upload.effect.id < 16) Effects[Upload.effect.id] = Upload.effect;
			Upload.retval = 0;
			ioctl(Pad, UI_END_FF_UPLOAD, &Upload);
		}
		else if (Event.type == EV_UINPUT && Event.code == UI_FF_ERASE)
		{
			struct uinput_ff_erase Erase;
			memset(&Erase, 0, sizeof(Erase)); Erase.request_id = Event.value;
			ioctl(Pad, UI_BEGIN_FF_ERASE, &Erase); Erase.retval = 0; ioctl(Pad, UI_END_FF_ERASE, &Erase);
		}
		else if (Event.type == EV_FF && Event.code < 16)
		{
			if (Event.value) printf("%7.2f rumble strong %u weak %u\n", Now() - Start, Effects[Event.code].u.rumble.strong_magnitude, Effects[Event.code].u.rumble.weak_magnitude);
			else printf("%7.2f rumble stop\n", Now() - Start);
			fflush(stdout);
		}
	}
}

int main(void)
{
	Pad = open("/dev/uinput", O_RDWR | O_NONBLOCK);
	if (Pad < 0) { perror("/dev/uinput"); return 1; }
	static const int Keys[] = { BTN_A, BTN_B, BTN_X, BTN_Y, BTN_TL, BTN_TR, BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR };
	ioctl(Pad, UI_SET_EVBIT, EV_KEY);
	for (unsigned i = 0; i < sizeof(Keys) / sizeof(Keys[0]); i++) ioctl(Pad, UI_SET_KEYBIT, Keys[i]);
	ioctl(Pad, UI_SET_EVBIT, EV_ABS);
	static const int Axes[] = { ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y };
	for (unsigned i = 0; i < 8; i++)
	{
		struct uinput_abs_setup Setup;
		memset(&Setup, 0, sizeof(Setup)); Setup.code = Axes[i];
		const int Trigger = Axes[i] == ABS_Z || Axes[i] == ABS_RZ, Hat = Axes[i] == ABS_HAT0X || Axes[i] == ABS_HAT0Y;
		Setup.absinfo.minimum = Trigger ? 0 : Hat ? -1 : -32768; Setup.absinfo.maximum = Trigger ? 255 : Hat ? 1 : 32767;
		ioctl(Pad, UI_ABS_SETUP, &Setup);
	}
	ioctl(Pad, UI_SET_EVBIT, EV_FF);
	ioctl(Pad, UI_SET_FFBIT, FF_RUMBLE);
	struct uinput_setup Setup;
	memset(&Setup, 0, sizeof(Setup));
	Setup.id.bustype = BUS_USB; Setup.id.vendor = 0x045e; Setup.id.product = 0x028e; Setup.id.version = 0x0114;
	Setup.ff_effects_max = 16;
	strcpy(Setup.name, "Microsoft X-Box 360 pad");
	if (ioctl(Pad, UI_DEV_SETUP, &Setup) < 0 || ioctl(Pad, UI_DEV_CREATE) < 0) { perror("uinput setup"); return 1; }
	Drain(500);
	char Line[256], Name[64], Side[16];
	int A, B;
	while (fgets(Line, sizeof(Line), stdin))
	{
		if (sscanf(Line, "down %63s", Name) == 1 && Button(Name) >= 0) { Emit(EV_KEY, Button(Name), 1); Emit(EV_SYN, SYN_REPORT, 0); }
		else if (sscanf(Line, "up %63s", Name) == 1 && Button(Name) >= 0) { Emit(EV_KEY, Button(Name), 0); Emit(EV_SYN, SYN_REPORT, 0); }
		else if (sscanf(Line, "trigger %15s %d", Side, &A) == 2) { Emit(EV_ABS, Side[0] == 'l' ? ABS_Z : ABS_RZ, A); Emit(EV_SYN, SYN_REPORT, 0); }
		else if (sscanf(Line, "stick %15s %d %d", Side, &A, &B) == 3) { Emit(EV_ABS, Side[0] == 'l' ? ABS_X : ABS_RX, A); Emit(EV_ABS, Side[0] == 'l' ? ABS_Y : ABS_RY, B); Emit(EV_SYN, SYN_REPORT, 0); }
		else if (sscanf(Line, "sleep %d", &A) == 1) { Drain(A); continue; }
		Drain(0);
	}
	Drain(200);
	ioctl(Pad, UI_DEV_DESTROY);
	return 0;
}
