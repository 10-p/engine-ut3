// Visual C++'s rand() and srand(): the game's own stream (Core's appRand, UT3SpeedTreeRand), as on Windows, where the
// trees and the game draw from the C library's one stream of the thread. See port.h.
int UT3SpeedTreeRand(void);
void UT3SpeedTreeSrand(unsigned int Seed);

void SpeedTreeMsvcSrand(unsigned int Seed)
{
	UT3SpeedTreeSrand(Seed);
}

int SpeedTreeMsvcRand(void)
{
	return UT3SpeedTreeRand();
}
