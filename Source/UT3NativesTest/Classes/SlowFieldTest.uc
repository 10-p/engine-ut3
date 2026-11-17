/**
 * Slow field test: "?Mutator=UT3NativesTest.SlowFieldTest" gives the player a Titan Pack slow field (UT3Gold's
 * UTSlowField_Content) once the match has begun, with six seconds left so that it grows, turns, fades and shrinks
 * within the test, and logs every frame the field mesh's scale (1/1000) and yaw, the time left (ms) and whether its
 * effects are on ("SF ..." lines; tools/dev/world-ab.sh runs it on retail's exe and ours). Ends the program after
 * MaxFrames frames.
 */
class SlowFieldTest extends Mutator;

var UTSlowField Field;
var int Frame;
var int MaxFrames;

event Tick(float DeltaTime)
{
	local UTPawn P;
	local class<UTSlowField> FieldClass;

	if (Frame == 0)
	{
		if (WorldInfo.GRI == None || !WorldInfo.GRI.bMatchHasBegun)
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
		FieldClass = class<UTSlowField>(DynamicLoadObject("UT3Gold.UTSlowField_Content", class'Class'));
		Field = Spawn(FieldClass, P,, P.Location);
		`log("SF given" @ FieldClass @ Field @ P);
		if (Field == None)
		{
			ConsoleCommand("exit");
			return;
		}
		Field.TimeRemaining = 6.0;
		Field.GiveTo(P);
	}
	Frame++;
	if (Field == None || Field.bDeleteMe)
	{
		`log("SF" @ Frame @ "gone");
	}
	else
	{
		`log("SF" @ Frame @ Field.bEffectsOn @ Round(Field.TimeRemaining * 1000)
			@ Round(Field.SlowFieldMesh.Scale3D.X * 1000) @ Round(Field.SlowFieldMesh.Scale3D.Y * 1000)
			@ Round(Field.SlowFieldMesh.Scale3D.Z * 1000) @ Field.SlowFieldMesh.Rotation.Yaw);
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
