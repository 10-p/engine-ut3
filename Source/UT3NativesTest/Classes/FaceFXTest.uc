/**
 * FaceFX test: "?Mutator=UT3NativesTest.FaceFXTest" puts one FaceFXTestActor in the level, which plays a retail
 * FaceFX animation and logs the face's bones every frame (tools/dev/facefx-test.sh runs it on retail's exe and ours).
 */
class FaceFXTest extends Mutator;

function PostBeginPlay()
{
	Super.PostBeginPlay();
	Spawn(class'FaceFXTestActor');
}
