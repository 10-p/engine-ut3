// Visual C++'s rand(): a linear congruential generator of which the upper 15 bits are handed out. See msvcrand.h.
static unsigned int State = 1;

void SpeedTreeMsvcSrand(unsigned int Seed)
{
	State = Seed;
}

int SpeedTreeMsvcRand(void)
{
	State = State * 214013u + 2531011u;
	return (int)((State >> 16) & 0x7fff);
}
