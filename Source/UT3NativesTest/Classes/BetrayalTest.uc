/**
 * Betrayal natives test: "DM-Deck?Game=UTGame.UTBetrayalGame?Mutator=UT3NativesTest.BetrayalTest". Once the match has
 * begun and the player stands at a fixed player start (the lowest X, then Y: the two executables pick a random one
 * to spawn at), it adds three player infos and two pawns beside the player and two alliances, then logs ("BT ..." lines;
 * tools/dev/world-ab.sh runs it on retail's exe and ours):
 * - GetBetrayalPRIFor and OnSameTeam for every actor and pair of the set (the player's controller, pawn and info, the
 *   added infos and pawns, this mutator, an alliance; not None, which retail's GetBetrayalPRIFor does not check);
 * - the pawns' GetTeamNum with and without a team invitation shot;
 * - every frame, the pawns' body colour that the native tick sets for a local player's allies, while the alliances
 *   change: the player and the first pawn allied, then apart, then the player in no alliance.
 * The alliances are set again each frame before the pawns tick, so that the game's own pairing does not decide them.
 * Ends the program after MaxFrames frames.
 */
class BetrayalTest extends Mutator;

var UTBetrayalGRI GRI;
var Controller C;
var UTBetrayalPawn P, Q1, Q2;
var UTBetrayalPRI R0, R1, R2, R3;
var UTBetrayalTeam T1, T2;
var array<Actor> Set;
var int Frame;
var int MaxFrames;
var int Settle;

function string Id(Actor A)
{
	local int i;

	if (A == None)
	{
		return "none";
	}
	for (i = 0; i < Set.Length; i++)
	{
		if (Set[i] == A)
		{
			return "a" $ i;
		}
	}
	return "other";
}

function Alliances()
{
	R0.CurrentTeam = (Frame < 40) ? T1 : None;
	R1.CurrentTeam = (Frame < 20) ? T1 : T2;
	R2.CurrentTeam = T2;
	R3.CurrentTeam = None;
}

function LogBody(string Label, UTBetrayalPawn X)
{
	if (X == None || X.bDeleteMe)
	{
		`log("BT" @ Frame @ Label @ "gone");
		return;
	}
	`log("BT" @ Frame @ Label @ Round(X.BodyMatColor.R * 100) @ Round(X.BodyMatColor.G * 100) @ Round(X.BodyMatColor.B * 100)
		@ Round(X.CurrentBodyMatColor.R * 100) @ Round(X.CurrentBodyMatColor.B * 100)
		@ Round(X.RemainingBodyMatDuration * 100) @ Round(X.ClientBodyMatDuration * 100) @ Round(X.BodyMatFadeDuration * 100)
		@ X.CompressedBodyMatColor.Pitch @ X.CompressedBodyMatColor.Yaw @ X.CompressedBodyMatColor.Roll);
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

/** A Betrayal pawn on the first free spot of a ring around the player, at the given distance. */
function UTBetrayalPawn PawnBeside(float Distance)
{
	local UTBetrayalPawn X;
	local vector Offset;
	local int i;

	for (i = 0; i < 8 && X == None; i++)
	{
		Offset.X = Distance * Cos(i * 0.785398);
		Offset.Y = Distance * Sin(i * 0.785398);
		Offset.Z = 20;
		X = Spawn(class'UTBetrayalPawn',,, P.Location + Offset);
	}
	return X;
}

function bool Begin()
{
	local int i, j;
	local string Line;
	local PlayerStart Start;

	GRI = UTBetrayalGRI(WorldInfo.GRI);
	if (P == None)
	{
		foreach WorldInfo.AllPawns(class'UTBetrayalPawn', P)
		{
			break;
		}
		Start = FixedStart();
		if (GRI == None || P == None || P.Controller == None || UTBetrayalPRI(P.PlayerReplicationInfo) == None || Start == None)
		{
			P = None;
			return false;
		}
		P.SetLocation(Start.Location);
		P.SetRotation(Start.Rotation);
		P.Velocity = vect(0,0,0);
		`log("BT at" @ Start @ Round(Start.Location.X) @ Round(Start.Location.Y) @ Round(Start.Location.Z));
		return false;
	}
	Settle++;
	if (Settle < 30 || P.Physics != PHYS_Walking)
	{
		return false;
	}
	C = P.Controller;
	R0 = UTBetrayalPRI(P.PlayerReplicationInfo);
	R1 = Spawn(class'UTBetrayalPRI');
	R2 = Spawn(class'UTBetrayalPRI');
	R3 = Spawn(class'UTBetrayalPRI');
	T1 = Spawn(class'UTBetrayalTeam');
	T2 = Spawn(class'UTBetrayalTeam');
	Q1 = PawnBeside(150);
	Q2 = PawnBeside(300);
	`log("BT made" @ (R1 != None) @ (R2 != None) @ (R3 != None) @ (T1 != None) @ (T2 != None) @ (Q1 != None) @ (Q2 != None));
	if (Q1 == None || Q2 == None)
	{
		ConsoleCommand("exit");
		return false;
	}
	Q1.PlayerReplicationInfo = R1;
	Q2.PlayerReplicationInfo = R2;
	Set[0] = C; Set[1] = P; Set[2] = R0; Set[3] = R1; Set[4] = R2; Set[5] = R3; Set[6] = Q1; Set[7] = Q2;
	Set[8] = self; Set[9] = T1;
	Alliances();

	for (i = 0; i < Set.Length; i++)
	{
		`log("BT pri" @ Id(Set[i]) @ Id(GRI.GetBetrayalPRIFor(Set[i])));
	}
	for (i = 0; i < Set.Length; i++)
	{
		Line = "BT same" @ Id(Set[i]);
		for (j = 0; j < Set.Length; j++)
		{
			Line = Line @ GRI.OnSameTeam(Set[i], Set[j]);
		}
		`log(Line);
	}
	for (i = 0; i < 2; i++)
	{
		P.bTeamInvitation = (i == 1);
		Q1.bTeamInvitation = (i == 1);
		Q2.bTeamInvitation = (i == 1);
		`log("BT team" @ i @ P.GetTeamNum() @ Q1.GetTeamNum() @ Q2.GetTeamNum());
	}
	P.bTeamInvitation = false;
	Q1.bTeamInvitation = false;
	Q2.bTeamInvitation = false;
	return true;
}

event Tick(float DeltaTime)
{
	if (Frame == 0)
	{
		if (WorldInfo.GRI == None || !WorldInfo.GRI.bMatchHasBegun || !Begin())
		{
			return;
		}
	}
	Frame++;
	Alliances();
	LogBody("P", P);
	LogBody("Q1", Q1);
	LogBody("Q2", Q2);
	if (Frame >= MaxFrames)
	{
		ConsoleCommand("exit");
	}
}

defaultproperties
{
	MaxFrames=60
}
