/**
 * Link generator test: "?Mutator=UT3NativesTest.LinkGeneratorTest" puts a deployed Titan Pack link generator
 * (UT3Gold's UTLinkGeneratorRed) and a Scorpion at half health of the same team beside the player once the match has
 * begun and 15 seconds of world time have passed, and logs every frame whether the generator is deployed, its charge, whether its first slot holds the
 * Scorpion, the Scorpion's health and the generator's last heal time on that slot (ms) ("LG ..." lines;
 * tools/dev/world-ab.sh runs it on retail's exe and ours). The beams of free slots wander at random and are not
 * logged. Ends the program after MaxFrames frames.
 */
class LinkGeneratorTest extends Mutator;

var UTLinkGenerator Gen;
var UTVehicle Veh;
var int Frame;
var int MaxFrames;

event Tick(float DeltaTime)
{
	local UTPawn P;
	local class<UTLinkGenerator> GenClass;
	local class<UTVehicle> VehClass;
	local vector Ahead;

	if (Frame == 0)
	{
		// the same moment of world time on both executables (the generator's charge rules read it)
		if (WorldInfo.GRI == None || !WorldInfo.GRI.bMatchHasBegun || WorldInfo.TimeSeconds < 15.0)
		{
			return;
		}
		foreach WorldInfo.AllPawns(class'UTPawn', P)
		{
			break;
		}
		if (P == None)
		{
			return;
		}
		GenClass = class<UTLinkGenerator>(DynamicLoadObject("UT3Gold.UTLinkGeneratorRed", class'Class'));
		VehClass = class<UTVehicle>(DynamicLoadObject("UTGameContent.UTVehicle_Scorpion_Content", class'Class'));
		Ahead = vector(P.Rotation);
		Ahead.Z = 0;
		Gen = Spawn(GenClass,,, P.Location + Ahead * 300,,, true);
		Veh = Spawn(VehClass,,, P.Location + Ahead * 700 + vect(0,0,100),,, true);
		`log("LG made" @ Gen @ Veh);
		if (Gen == None || Veh == None)
		{
			ConsoleCommand("exit");
			return;
		}
		Gen.TeamNum = 0;
		Veh.SetTeamNum(0);
		Veh.Health = Veh.default.Health / 2;
		Gen.PerformDeploy();
	}
	Frame++;
	if (Gen == None || Gen.bDeleteMe)
	{
		`log("LG" @ Frame @ "gone" @ Veh.Health);
	}
	else
	{
		`log("LG" @ Frame @ Gen.bDeployed @ Gen.AvailableCharge @ (Gen.LinkedTo[0] == Veh) @ Veh.Health
			@ Round(Gen.LastHealTime[0] * 1000));
	}
	if (Frame >= MaxFrames)
	{
		ConsoleCommand("exit");
	}
}

defaultproperties
{
	MaxFrames=240
}
