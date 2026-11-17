/**
 * Hero size test: "?Mutator=UT3NativesTest.HeroFitsTest" calls UTPawn.HeroFits on the player's pawn once the match
 * has begun and the pawn stands at a fixed player start (the lowest X, then Y: the two executables pick a random one
 * to spawn at), with the pawn moved against a wall: at the super hero's size, at a size that fits nowhere, then at the
 * hero's. Every call and then every frame logs the answer, the pawn's location (1/10),
 * its cylinder (1/10) and whether it is crouched ("HF ..." lines; tools/dev/world-ab.sh runs it on retail's exe and
 * ours). Ends the program after MaxFrames frames.
 */
class HeroFitsTest extends Mutator;

var UTPawn P;
var int Frame;
var int MaxFrames;
var int Settle;

function LogPawn(string What)
{
	`log("HF" @ Frame @ What @ Round(P.Location.X * 10) @ Round(P.Location.Y * 10) @ Round(P.Location.Z * 10)
		@ Round(P.CylinderComponent.CollisionRadius * 10) @ Round(P.CylinderComponent.CollisionHeight * 10)
		@ P.bIsCrouched @ P.Physics);
}

function Try(float NewRadius, float NewHeight)
{
	local bool bFits;

	bFits = P.HeroFits(P, NewRadius, NewHeight);
	LogPawn("fits" @ Round(NewRadius) @ Round(NewHeight) @ bFits);
}

function ToWall()
{
	local vector HitLocation, HitNormal, Dir;
	local Actor HitActor;

	Dir = vect(1,0,0);
	HitActor = Trace(HitLocation, HitNormal, P.Location + Dir * 4000, P.Location, false);
	if (HitActor != None)
	{
		P.SetLocation(HitLocation - Dir * (P.CylinderComponent.CollisionRadius + 2));
	}
	LogPawn("wall" @ (HitActor != None));
}

/** The player start with the lowest X, then Y. */
function PlayerStart FixedStart()
{
	local PlayerStart S, Best;

	foreach WorldInfo.AllNavigationPoints(class'PlayerStart', S)
	{
		if (Best == None || S.Location.X < Best.Location.X || (S.Location.X == Best.Location.X && S.Location.Y < Best.Location.Y))
		{
			Best = S;
		}
	}
	return Best;
}

event Tick(float DeltaTime)
{
	local PlayerStart Start;

	if (Frame == 0)
	{
		if (WorldInfo.GRI == None || !WorldInfo.GRI.bMatchHasBegun)
		{
			return;
		}
		if (P == None)
		{
			foreach WorldInfo.AllPawns(class'UTPawn', P)
			{
				break;
			}
			Start = FixedStart();
			if (P == None || Start == None)
			{
				P = None;
				return;
			}
			P.SetLocation(Start.Location);
			P.SetRotation(Start.Rotation);
			P.Velocity = vect(0,0,0);
			`log("HF at" @ Start @ Round(Start.Location.X) @ Round(Start.Location.Y) @ Round(Start.Location.Z));
			return;
		}
		Settle++;
		if (Settle < 30 || P.Physics != PHYS_Walking)
		{
			return;
		}
	}
	Frame++;
	if (P == None || P.bDeleteMe)
	{
		`log("HF" @ Frame @ "gone");
	}
	else if (Frame == 1)
	{
		LogPawn("start");
		ToWall();
	}
	else if (Frame == 2)
	{
		Try(84, 176);
	}
	else if (Frame == 3)
	{
		Try(2000, 2000);
	}
	else if (Frame == 4)
	{
		Try(42, 88);
	}
	else
	{
		LogPawn("frame");
	}
	if (Frame >= MaxFrames)
	{
		ConsoleCommand("exit");
	}
}

defaultproperties
{
	MaxFrames=60
}
