/**
 * Fall watch: "?Mutator=UT3NativesTest.FallWatch" logs, twice a second, every pawn or vehicle falling faster than
 * 2000 units a second ("FW ..." lines: its class, where it is, its speed down, its physics, what it stands on or
 * drives, and where it last was while not falling), to find where things go through a map.
 */
class FallWatch extends Mutator;

struct FWatched
{
	var Pawn P;
	var vector LastSafe;
	var bool bReported;
};
var array<FWatched> Watched;

function PostBeginPlay()
{
	Super.PostBeginPlay();
	SetTimer(0.5, true);
}

function Timer()
{
	local Pawn P;
	local int i;
	local bool bFound;
	local FWatched W;

	foreach WorldInfo.AllPawns(class'Pawn', P)
	{
		bFound = false;
		for (i = 0; i < Watched.Length; i++)
		{
			if (Watched[i].P == P)
			{
				bFound = true;
				break;
			}
		}
		if (!bFound)
		{
			W.P = P;
			W.LastSafe = P.Location;
			W.bReported = false;
			Watched[Watched.Length] = W;
			i = Watched.Length - 1;
		}
		if (P.Velocity.Z > -2000)
		{
			Watched[i].LastSafe = P.Location;
			Watched[i].bReported = false;
		}
		else if (!Watched[i].bReported)
		{
			Watched[i].bReported = true;
			`log("FW" @ P.Class @ "at" @ P.Location @ "down" @ int(-P.Velocity.Z) @ "physics" @ P.Physics @ "base" @ P.Base
				@ "vehicle" @ P.DrivenVehicle @ "last safe" @ Watched[i].LastSafe);
		}
	}
}
