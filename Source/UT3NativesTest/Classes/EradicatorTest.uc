/**
 * Eradicator natives test: "WAR-Torlan?Mutator=UT3NativesTest.EradicatorTest". Once the match has begun it places a
 * Titan Pack Eradicator beside the player, moved first to a fixed player start (the lowest X, then Y: the two
 * executables pick a random one to spawn at), the vehicle held still, so that rigid body physics does not decide where it stands),
 * puts the player in its seat and turns the player's view a little every frame; at frame 30 it fires the cannon's
 * camera, at frame 60 it deploys it. Every frame it logs the vehicle's weapon rotation, its turret controllers'
 * desired rotations and GetTargetLocation with and without the alternate target, and whether the camera is out and
 * deployed ("ER ..." lines; tools/dev/world-ab.sh runs it on retail's exe and ours). Ends the program after
 * MaxFrames frames.
 */
class EradicatorTest extends Mutator;

var UTPawn P;
var Controller C;
var UTVehicle_Eradicator V;
var UTVWeap_SPMACannon Gun;
var int Frame;
var int MaxFrames;
var int Settle;

function string RotText(rotator R)
{
	return (R.Pitch & 65535) @ (R.Yaw & 65535) @ (R.Roll & 65535);
}

function string VecText(vector X)
{
	return Round(X.X) @ Round(X.Y) @ Round(X.Z);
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

/** Moves the player to the fixed start, then (once it has stood there for 30 frames) places the vehicle. */
function bool Begin()
{
	local class<UTVehicle_Eradicator> VehicleClass;
	local vector Offset;
	local int i;
	local PlayerStart Start;

	if (P == None)
	{
		foreach WorldInfo.AllPawns(class'UTPawn', P)
		{
			break;
		}
		Start = FixedStart();
		if (P == None || P.Controller == None || Start == None)
		{
			P = None;
			return false;
		}
		P.SetLocation(Start.Location);
		P.SetRotation(Start.Rotation);
		P.Velocity = vect(0,0,0);
		`log("ER at" @ Start @ Round(Start.Location.X) @ Round(Start.Location.Y) @ Round(Start.Location.Z));
		return false;
	}
	Settle++;
	if (Settle < 30 || P.Physics != PHYS_Walking)
	{
		return false;
	}
	C = P.Controller;
	VehicleClass = class<UTVehicle_Eradicator>(DynamicLoadObject("UT3Gold.UTVehicle_Eradicator_Content", class'Class'));
	for (i = 0; i < 8 && V == None; i++)
	{
		Offset.X = 600 * Cos(i * 0.785398);
		Offset.Y = 600 * Sin(i * 0.785398);
		Offset.Z = 100;
		V = Spawn(VehicleClass,,, P.Location + Offset, rot(0,0,0));
	}
	`log("ER made" @ VehicleClass @ (V != None) @ i);
	if (V == None)
	{
		ConsoleCommand("exit");
		return false;
	}
	V.SetPhysics(PHYS_None);
	`log("ER enter" @ V.DriverEnter(P) @ V.Seats.Length);
	Gun = UTVWeap_SPMACannon(V.Seats[0].Gun);
	return true;
}

event Tick(float DeltaTime)
{
	local string Line;
	local int i;
	local rotator View;

	if (Frame == 0)
	{
		if (WorldInfo.GRI == None || !WorldInfo.GRI.bMatchHasBegun || !Begin())
		{
			return;
		}
	}
	Frame++;
	if (V == None || V.bDeleteMe)
	{
		`log("ER" @ Frame @ "gone");
	}
	else
	{
		View.Yaw = Frame * 300;
		View.Pitch = 1000 + Frame * 40;
		if (V.Controller != None)
		{
			V.Controller.SetRotation(View);
		}
		if (Gun != None && Frame == 30)
		{
			Gun.BeginFire(1);
		}
		if (Gun != None && Frame == 31)
		{
			Gun.EndFire(1);
		}
		if (Gun != None && Frame == 60)
		{
			Gun.BeginFire(0);
		}
		if (Gun != None && Frame == 61)
		{
			Gun.EndFire(0);
		}
		Line = "ER" @ Frame @ RotText(V.WeaponRotation);
		for (i = 0; i < V.Seats[0].TurretControllers.Length; i++)
		{
			Line = Line @ RotText(V.Seats[0].TurretControllers[i].DesiredBoneRotation);
		}
		Line = Line @ VecText(V.GetTargetLocation(None, false)) @ VecText(V.GetTargetLocation(None, true));
		if (Gun != None && Gun.RemoteCamera != None)
		{
			Line = Line @ "camera" @ Gun.RemoteCamera.bDeployed @ VecText(Gun.RemoteCamera.Location);
		}
		`log(Line);
	}
	if (Frame >= MaxFrames)
	{
		ConsoleCommand("exit");
	}
}

defaultproperties
{
	MaxFrames=120
}
