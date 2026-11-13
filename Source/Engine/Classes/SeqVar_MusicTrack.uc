/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */
class SeqVar_MusicTrack extends SeqVar_Object
	native(Sequence)
	DependsOn(MusicTrackDataStructures);




/**
 * This is the music track to play
 **/
var() MusicTrackStruct MusicTrack;



cpptext
{
	virtual UObject** GetObjectRef( INT Idx )
	{
		if( Idx != 0 )
		{
			return NULL;
		}
		return &ObjValue;
	}

	virtual FString GetValueStr()
	{
		return FString::Printf(TEXT("%s"),ObjValue!=NULL?*ObjValue->GetName():TEXT("???"));
	}

	virtual void OnExport()
	{
		ObjValue = NULL;
	}

	// USequenceVariable interface
	virtual void DrawExtraInfo(FCanvas* Canvas, const FVector& CircleCenter);

	virtual UBOOL SupportsProperty(UProperty *Property)
	{
		UStructProperty *Prop = Property->IsA(UArrayProperty::StaticClass()) ? Cast<UStructProperty>(((UArrayProperty*)Property)->Inner) : Cast<UStructProperty>(Property);
		return (Prop != NULL && Prop->Struct->GetFName() == FName(TEXT("MusicTrackBank")));
	}

	virtual void PublishValue(USequenceOp *Op, UProperty *Property, FSeqVarLink &VarLink);
	virtual void PopulateValue(USequenceOp *Op, UProperty *Property, FSeqVarLink &VarLink);
}



defaultproperties
{
	ObjName="Music Track"
	ObjCategory="Sound"
	ObjColor=(R=255,G=0,B=255,A=255)
	SupportedClasses.Empty
}
