/**
 * PerfMem
 *
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */


#ifndef __PERF_MEM_H__
#define __PERF_MEM_H__



enum PerfMemRunResult
{
	PMRR_Unknown,
	PMRR_OOM,
	PMRR_Passed,
};


static FString RunResultValues[3] = { TEXT("Unknown"), TEXT("OOM"), TEXT("Passed") };


struct MemRunDatum
{

private:
	MemRunDatum();

	FString Prefix;
	FString LevelName;
	INT BuiltFromChangelist;

	PerfMemRunResult RunResult;


public:

	MemRunDatum( FString InLevelName, INT InBuiltFromChangelist, PerfMemRunResult InRunResult );

	FString GetInsertSQLOld() const;

	FString GetInsertSQL() const;

	void WriteToBatFile();

};








#endif // __PERF_MEM_H__
