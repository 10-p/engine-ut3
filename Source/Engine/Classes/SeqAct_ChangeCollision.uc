/**
 *
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */


class SeqAct_ChangeCollision extends SequenceAction
	native(Sequence);

cpptext
{
	void UpdateObject()
	{
		Super::UpdateObject();
		if (bBlockActors)
		{
			CollisionType = COLLIDE_BlockAll;
		}
		else
		if (bCollideActors)
		{
			CollisionType = COLLIDE_TouchAll;
		}
		else
		{
			CollisionType = COLLIDE_NoCollision;
		}
	}
};

var() editconst const bool bCollideActors;
var() editconst const bool bBlockActors;
var() editconst const bool bIgnoreEncroachers;

var() Actor.ECollisionType CollisionType;

defaultproperties
{
	ObjClassVersion=5

	ObjName="Change Collision"
	ObjCategory="Actor"
}
