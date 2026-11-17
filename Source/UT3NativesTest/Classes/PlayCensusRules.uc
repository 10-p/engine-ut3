/** The game rules PlayCensus adds: counts kills, suicides and objectives, and logs the end of the match. */
class PlayCensusRules extends GameRules;

var int Kills, Suicides, Objectives;

function ScoreKill(Controller Killer, Controller Killed)
{
	if (Killer == None || Killer == Killed)
		Suicides++;
	else
		Kills++;
	Super.ScoreKill(Killer, Killed);
}

function ScoreObjective(PlayerReplicationInfo Scorer, int Score)
{
	Objectives++;
	Super.ScoreObjective(Scorer, Score);
}

function bool CheckEndGame(PlayerReplicationInfo Winner, string Reason)
{
	local bool bEnd;

	bEnd = Super.CheckEndGame(Winner, Reason);
	if (bEnd)
	{
		`log("PC end" @ Reason @ "kills" @ Kills @ "suicides" @ Suicides @ "objectives" @ Objectives);
	}
	return bEnd;
}
