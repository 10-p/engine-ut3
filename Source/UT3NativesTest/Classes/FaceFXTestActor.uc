/**
 * Plays Reaper's first line of the campaign intro (CH_TwinSouls_Cine, the only FaceFX data retail ships) on his
 * cinematic mesh and logs, every frame, whether FaceFX is playing, the clock it plays by (ms since the line began)
 * and the frame's length (ms), and where the face bones are in the mesh's own space ("FX ..." lines, positions in
 * 1/1000 unit, rotations in 1/10000). The line starts once the match has begun (a game stops what its actors play
 * as it starts the match), frames count from there, and the test ends the program after MaxFrames frames.
 */
class FaceFXTestActor extends Actor;

var() const SkeletalMeshComponent Face;
var FaceFXAnimSet AnimSet;
var array<name> Bones;
var int Frame;
var int MaxFrames;
var float StartTime;

event PostBeginPlay()
{
	local SkeletalMesh M;

	Super.PostBeginPlay();
	M = SkeletalMesh(DynamicLoadObject("CH_TwinSouls_Cine.Mesh.SK_CH_TwinSouls_Reaper_Cine", class'SkeletalMesh'));
	AnimSet = FaceFXAnimSet(DynamicLoadObject("CH_TwinSouls_Cine.FaceFX.Reaper_Cine_Intro", class'FaceFXAnimSet'));
	`log("FX mesh" @ M @ "set" @ AnimSet);
	if (M == None || AnimSet == None)
	{
		ConsoleCommand("exit");
		return;
	}
	`log("FX asset" @ M.FaceFXAsset);
	Face.SetSkeletalMesh(M);
}

/** A position in 1/1000 unit and a rotation in 1/10000, as whole numbers so that both logs print them alike. */
function string BoneText(name Bone)
{
	local vector L;
	local quat Q;

	L = Face.GetBoneLocation(Bone, 1);
	Q = Face.GetBoneQuaternion(Bone, 1);
	return Bone @ Round(L.X * 1000) @ Round(L.Y * 1000) @ Round(L.Z * 1000)
		@ Round(Q.X * 10000) @ Round(Q.Y * 10000) @ Round(Q.Z * 10000) @ Round(Q.W * 10000);
}

event Tick(float DeltaTime)
{
	local int i;

	if (Frame == 0)
	{
		if (AnimSet == None || WorldInfo.GRI == None || !WorldInfo.GRI.bMatchHasBegun)
		{
			return;
		}
		StartTime = WorldInfo.AudioTimeSeconds;
		// a set's one group carries the set's name
		`log("FX play" @ Face.PlayFaceFXAnim(AnimSet, "Bishop_Provide_Cover", "Reaper_Cine_Intro") @ Face.IsPlayingFaceFXAnim());
	}
	Frame++;
	// FaceFX's clock is the world's audio time
	`log("FX frame" @ Frame @ Face.IsPlayingFaceFXAnim() @ Round((WorldInfo.AudioTimeSeconds - StartTime) * 1000) @ Round(DeltaTime * 1000));
	for (i = 0; i < Bones.Length; i++)
	{
		`log("FX" @ Frame @ BoneText(Bones[i]));
	}
	if (Frame >= MaxFrames)
	{
		ConsoleCommand("exit");
	}
}

defaultproperties
{
	Begin Object Class=SkeletalMeshComponent Name=FaceComponent
		bUpdateSkelWhenNotRendered=TRUE
	End Object
	Face=FaceComponent
	Components.Add(FaceComponent)

	Bones(0)=b_Head
	Bones(1)=b_MF_Face_Jaw
	Bones(2)=b_MF_Face_Lip_Btm_Mid
	Bones(3)=b_MF_Face_L_LipCorner
	Bones(4)=b_MF_Face_R_LipCorner
	Bones(5)=b_MF_Face_LtUpperEyeLid
	Bones(6)=b_MF_Face_R_EyeBrow_1
	Bones(7)=b_MF_Face_Tongue1
	MaxFrames=300
}
