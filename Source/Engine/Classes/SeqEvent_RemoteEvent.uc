/**
 * Activated by the ActivateRemoteEvent action.
 * Originator: current WorldInfo
 * Instigator: the actor that is assigned [in editor] as the ActivateRemoteEvent action's Instigator
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class SeqEvent_RemoteEvent extends SequenceEvent
	native(Sequence);

cpptext
{
	virtual void DrawExtraInfo(FCanvas* Canvas, const FVector& BoxCenter);
	virtual void UpdateStatus();
	virtual void PostEditChange(UProperty* PropertyThatChanged);
};
/** Name of this event for remote activation */
var() Name EventName;

defaultproperties
{
	ObjName="Remote Event"

	EventName=DefaultEvent
	bPlayerOnly=FALSE
}
