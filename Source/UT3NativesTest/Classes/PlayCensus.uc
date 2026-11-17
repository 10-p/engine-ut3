/**
 * Play census: "?Mutator=UT3NativesTest.PlayCensus" logs what happens in a match ("PC ..." lines), so that a match
 * on retail's exe and one on ours can be set side by side (tools/dev/mod-play.sh): the game class at the start,
 * then every 10 seconds the kills, suicides and objectives counted so far (through PlayCensusRules), the pawns,
 * vehicles and players in the level, the team scores and the best player score, and the end of the match.
 */
class PlayCensus extends Mutator;

var PlayCensusRules Rules;
var int Ticks;

function PostBeginPlay()
{
	Super.PostBeginPlay();
	WorldInfo.Game.AddGameRules(class'PlayCensusRules');
	foreach DynamicActors(class'PlayCensusRules', Rules)
	{
		break;
	}
	`log("PC start" @ WorldInfo.GetMapName(true) @ WorldInfo.Game.Class.GetPackageName() $ "." $ WorldInfo.Game.Class);
	SetTimer(10.0, true);
}

function Timer()
{
	local Pawn P;
	local int Pawns, Vehicles, i;
	local float Best;
	local string Teams;

	Ticks++;
	foreach WorldInfo.AllPawns(class'Pawn', P)
	{
		if (Vehicle(P) != None)
			Vehicles++;
		else if (P.Health > 0)
			Pawns++;
	}
	for (i = 0; i < WorldInfo.GRI.PRIArray.Length; i++)
	{
		if (WorldInfo.GRI.PRIArray[i] != None && WorldInfo.GRI.PRIArray[i].Score > Best)
			Best = WorldInfo.GRI.PRIArray[i].Score;
	}
	for (i = 0; i < WorldInfo.GRI.Teams.Length; i++)
	{
		if (WorldInfo.GRI.Teams[i] != None)
		{
			if (Teams != "")
				Teams = Teams $ "/";
			Teams = Teams $ int(WorldInfo.GRI.Teams[i].Score);
		}
	}
	if (Teams == "")
		Teams = "-";
	`log("PC" @ Ticks * 10 @ "kills" @ Rules.Kills @ "suicides" @ Rules.Suicides @ "objectives" @ Rules.Objectives
		@ "pawns" @ Pawns @ "vehicles" @ Vehicles @ "players" @ WorldInfo.GRI.PRIArray.Length
		@ "teams" @ Teams @ "best" @ int(Best));
}
