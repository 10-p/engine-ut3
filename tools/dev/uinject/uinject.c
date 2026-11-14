// uinject: a virtual keyboard and mouse (Linux uinput), driven by lines on standard input. Real input events, so
// they reach whatever window the desktop has given the keyboard and the pointer to, also on Wayland, where
// xdotool reaches nothing. For the UI walks on the real display (tools/dev/ui-walk.sh with UT3_INPUT=uinput).
//
//   cc -O1 -o uinject uinject.c
//   lines:  key <name>[+<name>...]    press and release (alt+Return holds alt around Return)
//           down <name> / up <name>   hold, release
//           move <dx> <dy>            relative pointer movement, in steps
//           abs <x> <y> <w> <h>       pointer to pixel x,y of a screen of w by h pixels
//           click [left|right|middle] press and release a mouse button
//           btndown <button> / btnup <button>   hold, release a mouse button (a drag: btndown, move ..., btnup)
//           sleep <milliseconds>
// Needs write access to /dev/uinput. Key names are X-like (Return, Escape, Up, F9, a, 1, space, Tab, alt, ctrl,
// shift, grave ...); letters are the keys of a US layout.
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int Keys = -1, Tablet = -1;

static void Emit(int Device, int Type, int Code, int Value)
{
	struct input_event Event;
	memset(&Event, 0, sizeof(Event));
	Event.type = Type; Event.code = Code; Event.value = Value;
	if (write(Device, &Event, sizeof(Event)) != sizeof(Event)) { perror("write"); }
}
static void Sync(int Device) { Emit(Device, EV_SYN, SYN_REPORT, 0); }

static const struct { const char* Name; int Code; } KeyNames[] = {
	{"Return", KEY_ENTER}, {"Escape", KEY_ESC}, {"Up", KEY_UP}, {"Down", KEY_DOWN}, {"Left", KEY_LEFT}, {"Right", KEY_RIGHT},
	{"Tab", KEY_TAB}, {"space", KEY_SPACE}, {"BackSpace", KEY_BACKSPACE}, {"alt", KEY_LEFTALT}, {"ctrl", KEY_LEFTCTRL},
	{"shift", KEY_LEFTSHIFT}, {"super", KEY_LEFTMETA}, {"grave", KEY_GRAVE}, {"minus", KEY_MINUS}, {"equal", KEY_EQUAL},
	{"period", KEY_DOT}, {"comma", KEY_COMMA}, {"slash", KEY_SLASH}, {"Home", KEY_HOME}, {"End", KEY_END},
	{"F1", KEY_F1}, {"F2", KEY_F2}, {"F3", KEY_F3}, {"F4", KEY_F4}, {"F5", KEY_F5}, {"F6", KEY_F6}, {"F7", KEY_F7},
	{"F8", KEY_F8}, {"F9", KEY_F9}, {"F10", KEY_F10}, {"F11", KEY_F11}, {"F12", KEY_F12},
	{"a", KEY_A}, {"b", KEY_B}, {"c", KEY_C}, {"d", KEY_D}, {"e", KEY_E}, {"f", KEY_F}, {"g", KEY_G}, {"h", KEY_H},
	{"i", KEY_I}, {"j", KEY_J}, {"k", KEY_K}, {"l", KEY_L}, {"m", KEY_M}, {"n", KEY_N}, {"o", KEY_O}, {"p", KEY_P},
	{"q", KEY_Q}, {"r", KEY_R}, {"s", KEY_S}, {"t", KEY_T}, {"u", KEY_U}, {"v", KEY_V}, {"w", KEY_W}, {"x", KEY_X},
	{"y", KEY_Y}, {"z", KEY_Z}, {"0", KEY_0}, {"1", KEY_1}, {"2", KEY_2}, {"3", KEY_3}, {"4", KEY_4}, {"5", KEY_5},
	{"6", KEY_6}, {"7", KEY_7}, {"8", KEY_8}, {"9", KEY_9},
};

static int KeyCode(const char* Name)
{
	for (unsigned i = 0; i < sizeof(KeyNames) / sizeof(KeyNames[0]); i++)
	{
		if (!strcmp(KeyNames[i].Name, Name)) { return KeyNames[i].Code; }
	}
	fprintf(stderr, "uinject: unknown key %s\n", Name);
	return -1;
}

static void Key(int Code, int Down) { if (Code >= 0) { Emit(Keys, EV_KEY, Code, Down); Sync(Keys); usleep(30000); } }

static int ButtonCode(const char* Name)
{
	return !strcmp(Name, "right") ? BTN_RIGHT : !strcmp(Name, "middle") ? BTN_MIDDLE : BTN_LEFT;
}

int main(void)
{
	// The keyboard with a relative mouse on it.
	Keys = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
	if (Keys < 0) { perror("/dev/uinput"); return 1; }
	ioctl(Keys, UI_SET_EVBIT, EV_KEY);
	for (unsigned i = 0; i < sizeof(KeyNames) / sizeof(KeyNames[0]); i++) { ioctl(Keys, UI_SET_KEYBIT, KeyNames[i].Code); }
	ioctl(Keys, UI_SET_KEYBIT, BTN_LEFT); ioctl(Keys, UI_SET_KEYBIT, BTN_RIGHT); ioctl(Keys, UI_SET_KEYBIT, BTN_MIDDLE);
	ioctl(Keys, UI_SET_EVBIT, EV_REL); ioctl(Keys, UI_SET_RELBIT, REL_X); ioctl(Keys, UI_SET_RELBIT, REL_Y);
	struct uinput_setup Setup;
	memset(&Setup, 0, sizeof(Setup));
	Setup.id.bustype = BUS_USB; Setup.id.vendor = 0x1d6b; Setup.id.product = 0x0104;
	strcpy(Setup.name, "ut3 walk keyboard and mouse");
	ioctl(Keys, UI_DEV_SETUP, &Setup);
	ioctl(Keys, UI_DEV_CREATE);

	// A pointer with absolute positions, for "abs".
	Tablet = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
	ioctl(Tablet, UI_SET_EVBIT, EV_KEY); ioctl(Tablet, UI_SET_KEYBIT, BTN_LEFT);
	ioctl(Tablet, UI_SET_EVBIT, EV_ABS); ioctl(Tablet, UI_SET_ABSBIT, ABS_X); ioctl(Tablet, UI_SET_ABSBIT, ABS_Y);
	ioctl(Tablet, UI_SET_PROPBIT, INPUT_PROP_DIRECT);
	struct uinput_abs_setup Abs;
	memset(&Abs, 0, sizeof(Abs));
	Abs.code = ABS_X; Abs.absinfo.maximum = 65535; ioctl(Tablet, UI_ABS_SETUP, &Abs);
	Abs.code = ABS_Y; ioctl(Tablet, UI_ABS_SETUP, &Abs);
	memset(&Setup, 0, sizeof(Setup));
	Setup.id.bustype = BUS_USB; Setup.id.vendor = 0x1d6b; Setup.id.product = 0x0105;
	strcpy(Setup.name, "ut3 walk pointer");
	ioctl(Tablet, UI_DEV_SETUP, &Setup);
	ioctl(Tablet, UI_DEV_CREATE);
	// the desktop needs a moment to take the new devices
	sleep(2);
	printf("ready\n"); fflush(stdout);

	char Line[512];
	while (fgets(Line, sizeof(Line), stdin))
	{
		char Word[64] = "", Arg[256] = "";
		int A = 0, B = 0, C = 0, D = 0;
		if (sscanf(Line, "%63s", Word) != 1) { continue; }
		if (!strcmp(Word, "key") && sscanf(Line, "%*s %255s", Arg) == 1)
		{
			// alt+Return: hold all but the last, tap the last, release in reverse
			int Codes[8], Count = 0;
			for (char* Part = strtok(Arg, "+"); Part && Count < 8; Part = strtok(NULL, "+")) { Codes[Count++] = KeyCode(Part); }
			for (int i = 0; i < Count; i++) { Key(Codes[i], 1); }
			usleep(50000);
			for (int i = Count - 1; i >= 0; i--) { Key(Codes[i], 0); }
		}
		else if (!strcmp(Word, "down") && sscanf(Line, "%*s %255s", Arg) == 1) { Key(KeyCode(Arg), 1); }
		else if (!strcmp(Word, "up") && sscanf(Line, "%*s %255s", Arg) == 1) { Key(KeyCode(Arg), 0); }
		else if (!strcmp(Word, "move") && sscanf(Line, "%*s %d %d", &A, &B) == 2)
		{
			// in steps, as a hand moves a mouse
			for (int Step = 0; Step < 10; Step++)
			{
				Emit(Keys, EV_REL, REL_X, A * (Step + 1) / 10 - A * Step / 10);
				Emit(Keys, EV_REL, REL_Y, B * (Step + 1) / 10 - B * Step / 10);
				Sync(Keys); usleep(15000);
			}
		}
		else if (!strcmp(Word, "abs") && sscanf(Line, "%*s %d %d %d %d", &A, &B, &C, &D) == 4 && C > 0 && D > 0)
		{
			Emit(Tablet, EV_ABS, ABS_X, (int)((A + 0.5) * 65535 / C));
			Emit(Tablet, EV_ABS, ABS_Y, (int)((B + 0.5) * 65535 / D));
			Sync(Tablet); usleep(30000);
		}
		else if (!strcmp(Word, "click"))
		{
			sscanf(Line, "%*s %255s", Arg);
			Emit(Keys, EV_KEY, ButtonCode(Arg), 1); Sync(Keys); usleep(120000);
			Emit(Keys, EV_KEY, ButtonCode(Arg), 0); Sync(Keys); usleep(30000);
		}
		else if ((!strcmp(Word, "btndown") || !strcmp(Word, "btnup")) && sscanf(Line, "%*s %255s", Arg) == 1)
		{
			Emit(Keys, EV_KEY, ButtonCode(Arg), !strcmp(Word, "btndown")); Sync(Keys); usleep(30000);
		}
		else if (!strcmp(Word, "sleep") && sscanf(Line, "%*s %d", &A) == 1) { usleep(A * 1000); }
		else { fprintf(stderr, "uinject: %s", Line); }
		printf("ok\n"); fflush(stdout);
	}
	ioctl(Keys, UI_DEV_DESTROY); ioctl(Tablet, UI_DEV_DESTROY);
	return 0;
}
