/*=============================================================================
	UnContentCookers.h: Content cooker helper objects.

	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

/*-----------------------------------------------------------------------------
	Cooking.
-----------------------------------------------------------------------------*/

/**
 * Helper structure containing information needed for separating bulk data from it's archive
 */
struct FCookedBulkDataInfo
{
	/** From last saving or StoreInSeparateFile call: Serialized flags for bulk data									*/
	DWORD	SavedBulkDataFlags;
	/** From last saving or StoreInSeparateFile call: Number of elements in bulk data array								*/
	INT		SavedElementCount;
	/** From last saving or StoreInSeparateFile call: Offset of bulk data into file or INDEX_NONE if no association		*/
	INT		SavedBulkDataOffsetInFile;
	/** From last saving or StoreInSeparateFile call: Size of bulk data on disk or INDEX_NONE if no association			*/
	INT		SavedBulkDataSizeOnDisk;
	/** Name of texture file cache if saved in one.																		*/
	FName	TextureFileCacheName;

	/**
	 * Serialize operator
	 *
	 * @param	Ar		Archive to serialize with
	 * @param	Info	Structure to serialize
	 * @return	Ar after having been used for serialization
	 */
	friend FArchive& operator<<( FArchive& Ar, FCookedBulkDataInfo& Info )
    {
        Ar << Info.SavedBulkDataFlags;
		Ar << Info.SavedElementCount;
		Ar << Info.SavedBulkDataOffsetInFile;
		Ar << Info.SavedBulkDataSizeOnDisk;
		Ar << Info.TextureFileCacheName;
		return Ar;
    }
};

/**
 * Serialized container class used for mapping a unique name to bulk data info.
 */
class UPersistentCookerData : public UObject
{
	DECLARE_CLASS(UPersistentCookerData,UObject,CLASS_Intrinsic,Editor);

	/**
	 * Create an instance of this class given a filename. First try to load from disk and if not found
	 * will construct object and store the filename for later use during saving.
	 *
	 * @param	Filename					Filename to use for serialization
	 * @param	bCreateIfNotFoundOnDisk		If FALSE, don't create if couldn't be found; return NULL.
	 * @return								instance of the container associated with the filename
	 */
	static UPersistentCookerData* CreateInstance( const TCHAR* Filename, UBOOL bCreateIfNotFoundOnDisk );
	
	/**
	 * Saves the data to disk.
	 */
	void SaveToDisk();

	/**
	 * Serialize function.
	 *
	 * @param	Ar	Archive to serialize with.
	 */
	virtual void Serialize(FArchive& Ar);

	/**
	 * Stores the bulk data info after creating a unique name out of the object and name of bulk data
	 *
	 * @param	Object					Object used to create unique name
	 * @param	BulkDataName			Unique name of bulk data within object, e.g. MipLevel_3
	 * @param	CookedBulkDataInfo		Data to store
	 */
	void SetBulkDataInfo( UObject* Object, const TCHAR* BulkDataName, const FCookedBulkDataInfo& CookedBulkDataInfo );
	
	/**
	 * Retrieves previously stored bulk data info data for object/ bulk data array name combination.
	 *
	 * @param	Object					Object used to create unique name
	 * @param	BulkDataName			Unique name of bulk data within object, e.g. MipLevel_3
	 * @return	cooked bulk data info if found, NULL otherwise
	 */
	FCookedBulkDataInfo* GetBulkDataInfo( UObject* Object, const TCHAR* BulkDataName );

	/**
	 * Gathers bulk data infos of objects in passed in Outer.
	 *
	 * @param	Outer	Outer to use for object traversal when looking for bulk data
	 */
	void GatherCookedBulkDataInfos( UObject* Outer );

	/**
	 * Dumps all bulk info data to the log.
	 */
	void DumpBulkDataInfos();

	/**
	 * Retrieves the file time if the file exists, otherwise looks at the cached data.
	 * This is used to retrieve file time of files we don't save out like empty destination files.
	 * 
	 * @param	Filename	Filename to look file age up
	 * @return	Timestamp of file in seconds
	 */
	DOUBLE GetFileTime( const TCHAR* Filename );

	/**
	 * Sets the time of the passed in file.
	 *
	 * @param	Filename		Filename to set file age
	 * @param	FileTime	Time to set
	 */
	void SetFileTime( const TCHAR* Filename, DOUBLE FileTime );

	/**
	 * Retrieves the cooked version of a previously cooked file.
	 * This is used to retrieve the version so we don't have to open the package to get it
	 * 
	 * @param	Filename	Filename to look version up
	 * @return	Cooked version of the file, or 0 if it doesn't exist
	 */
	INT GetFileCookedVersion( const TCHAR* Filename );

	/**
	 * Sets the version of the passed in file.
	 *
	 * @param	Filename		Filename to set version
	 * @param	CookedVersion	Version to set
	 */
	void SetFileCookedVersion( const TCHAR* Filename, INT CookedVersion );

	/**
	 * Sets the texture file cache waste in bytes.
	 *
	 * @param	NewWaste	New waste to set.
	 */
	void SetTextureFileCacheWaste( QWORD NewWaste )
	{
		TextureFileCacheWaste = NewWaste;
	}

	/**
	 * Returns current waste of texture file cache.
	 *
	 * @return waste of texture file cache in bytes.
	 */
	QWORD GetTextureFileCacheWaste()
	{
		return TextureFileCacheWaste;
	}

	/** Sets the path this CookerData object will be saved to. */
	void SetFilename(const TCHAR* InFilename)
	{
		Filename = InFilename;
	}

	/**
	 * Sets the last time that some non-seekfree packages were cooked. Used so that
	 * a map will cooked at next run, but without any non-seekfree packages cooked,
	 * will still be cooked.
	 */
	void SetLastNonSeekfreeCookTime();

	/**
	 * Gets the last time that some non-seekfree packages were cooked. Used so that
	 * a map will cooked at next run, but without any non-seekfree packages cooked,
	 * will still be cooked.
	 */
	DOUBLE GetLastNonSeekfreeCookTime()
	{
		return LastNonSeekfreeCookTime;
	}

	/**
	 * Merge another persistent cooker data object into this one
	 *
	 * @param Commendlet Commandlet object that is used to get archive for the base texture file cache
	 * @param OtherDirectory Directory used to find any TextureFileCache's used by the Other cooker data
	 */
	void Merge(UPersistentCookerData* Other, class UCookPackagesCommandlet* Commandlet, const TCHAR* OtherDirectory);

protected:
	/** Map from unique name to bulk data info data */
	TMap<FString,FCookedBulkDataInfo> CookedBulkDataInfoMap;

	/** Map from filename to file time. */
	TMap<FString,DOUBLE> FilenameToTimeMap;

	/** Map from filename to cooked package version. */
	TMap<FString,INT> FilenameToCookedVersion;

	/** 
	 * Amount of waste in bytes due to using texture file cache. Can accumulate over time due to the way textures 
	 * are updated in the file cache as we can only replace ones with the same size. An easy fix is to perform a full
	 * recook.
	 */
	QWORD TextureFileCacheWaste;

	/** Filename to use for serialization. */
	FString	Filename;

	/** Timestamp when seekfree cooking was done */
	DOUBLE LastNonSeekfreeCookTime;
};

