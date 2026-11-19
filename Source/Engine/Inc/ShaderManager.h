/*=============================================================================
	ShaderManager.h: Shader manager definitions.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

// Forward declarations.
class FShaderType;

extern EShaderPlatform GRHIShaderPlatform;

/** The minimum package version which stores valid compiled shaders.  This can be used to force a recompile of all shaders. */
#define VER_MIN_SHADER	VER_D3D10_SHADER_PARAMETER_CHANGES

/** Same as VER_MIN_SHADER, but for the licensee package version. */
#define LICENSEE_VER_MIN_SHADER	0

/** Controls discarding of shaders whose source .usf file has changed since the shader was compiled. */
extern UBOOL GAutoReloadChangedShaders;

/** A shader parameter's register binding. */
class FShaderParameter
{
public:
	FShaderParameter(): NumBytes(0) {}
	void Bind(const FShaderParameterMap& ParameterMap,const TCHAR* ParameterName,UBOOL bIsOptional = FALSE);
	friend FArchive& operator<<(FArchive& Ar,FShaderParameter& P);
	UBOOL IsBound() const { return NumBytes > 0; }
	UINT GetBufferIndex() const { return BufferIndex; }
	UINT GetBaseIndex() const { return BaseIndex; }
	UINT GetNumBytes() const { return NumBytes; }
private:
	WORD BufferIndex;
	WORD BaseIndex;
	WORD NumBytes;
};

/** A shader resource binding (just textures for now). */
class FShaderResourceParameter
{
public:
	FShaderResourceParameter(): NumResources(0) {}
	void Bind(const FShaderParameterMap& ParameterMap,const TCHAR* ParameterName,UBOOL bIsOptional = FALSE);
	friend FArchive& operator<<(FArchive& Ar,FShaderResourceParameter& P);
	UBOOL IsBound() const { return NumResources > 0; }
	UINT GetBaseIndex() const { return BaseIndex; }
	UINT GetNumResources() const { return NumResources; }
	UINT GetSamplerIndex() const { return SamplerIndex; }
private:
	WORD BaseIndex;
	WORD NumResources;
	WORD SamplerIndex;
};

/**
 * Pads a shader parameter value to the an integer number of shader registers.
 * @param Value - A pointer to the shader parameter value.
 * @param NumBytes - The number of bytes in the shader parameter value.
 * @return A pointer to the padded shader parameter value.
 */
FORCEINLINE const void* GetPaddedShaderParameterValue(const void* Value,UINT NumBytes)
{
	// Compute the number of bytes of padding to add, assuming the shader array element alignment is a power of two.
	const UINT NumPaddedBytes = Align(NumBytes,ShaderArrayElementAlignBytes);
	if(NumPaddedBytes != NumBytes)
	{
		// If padding is needed, use a lazily sized global buffer to hold the padded shader parameter value.
		static TArray<BYTE> PaddedShaderParameterValueBuffer;
		if((UINT)PaddedShaderParameterValueBuffer.Num() < NumPaddedBytes)
		{
			PaddedShaderParameterValueBuffer.Empty(NumPaddedBytes);
			PaddedShaderParameterValueBuffer.Add(NumPaddedBytes);
		}

		// Copy the shader parameter value into the padded shader buffer.
		appMemcpy(&PaddedShaderParameterValueBuffer(0),Value,NumBytes);

		// Write zeros to the rest of the padded buffer.
		appMemzero(&PaddedShaderParameterValueBuffer(NumBytes),NumPaddedBytes - NumBytes);

		return &PaddedShaderParameterValueBuffer(0);
	}
	else
	{
		// If padding isn't needed, simply return a pointer to the input value.
		return Value;
	}
}

/**
 * Sets the value of a vertex shader parameter.
 * A template parameter specified the type of the parameter value.
 */
template<class ParameterType>
void SetVertexShaderValue(
	FVertexShaderRHIParamRef VertexShader,
	const FShaderParameter& Parameter,
	const ParameterType& Value,
	UINT ElementIndex = 0
	)
{
	const UINT AlignedTypeSize = Align(sizeof(ParameterType),ShaderArrayElementAlignBytes);
	const INT NumBytesToSet = Min<INT>(sizeof(ParameterType),Parameter.GetNumBytes() - ElementIndex * AlignedTypeSize);
	if(NumBytesToSet > 0)
	{
		RHISetVertexShaderParameter(
			VertexShader,
			Parameter.GetBufferIndex(),
			Parameter.GetBaseIndex() + ElementIndex * AlignedTypeSize,
			(UINT)NumBytesToSet,
			&Value
			);
	}
}

/**
 * Sets the value of a pixel shader parameter.
 * A template parameter specified the type of the parameter value.
 */
template<class ParameterType>
void SetPixelShaderValue(
	FPixelShaderRHIParamRef PixelShader,
	const FShaderParameter& Parameter,
	const ParameterType& Value,
	UINT ElementIndex = 0
	)
{
	const UINT AlignedTypeSize = Align(sizeof(ParameterType),ShaderArrayElementAlignBytes);
	const INT NumBytesToSet = Min<INT>(sizeof(ParameterType),Parameter.GetNumBytes() - ElementIndex * AlignedTypeSize);
	if(NumBytesToSet > 0)
	{
		RHISetPixelShaderParameter(
			PixelShader,
			Parameter.GetBufferIndex(),
			Parameter.GetBaseIndex() + ElementIndex * AlignedTypeSize,
			(UINT)NumBytesToSet,
			&Value
			);
	}
}

/**
 * Sets the value of a vertex shader parameter array.
 * A template parameter specified the type of the parameter value.
 */
template<class ParameterType>
void SetVertexShaderValues(
	FVertexShaderRHIParamRef VertexShader,
	const FShaderParameter& Parameter,
	const ParameterType* Values,
	UINT NumElements,
	UINT BaseElementIndex = 0
	)
{
	const UINT AlignedTypeSize = Align(sizeof(ParameterType),ShaderArrayElementAlignBytes);
	const INT NumBytesToSet = Min<INT>(NumElements * AlignedTypeSize,Parameter.GetNumBytes() - BaseElementIndex * AlignedTypeSize);
	if(NumBytesToSet > 0)
	{
		RHISetVertexShaderParameter(
			VertexShader,
			Parameter.GetBufferIndex(),
			Parameter.GetBaseIndex() + BaseElementIndex * AlignedTypeSize,
			(UINT)NumBytesToSet,
			Values
			);
	}
}

/**
 * Sets the value of a pixel shader parameter array.
 * A template parameter specified the type of the parameter value.
 */
template<class ParameterType>
void SetPixelShaderValues(
	FPixelShaderRHIParamRef PixelShader,
	const FShaderParameter& Parameter,
	const ParameterType* Values,
	UINT NumElements,
	UINT BaseElementIndex = 0
	)
{
	const UINT AlignedTypeSize = Align(sizeof(ParameterType),ShaderArrayElementAlignBytes);
	const INT NumBytesToSet = Min<INT>(NumElements * AlignedTypeSize,Parameter.GetNumBytes() - BaseElementIndex * AlignedTypeSize);
	if(NumBytesToSet > 0)
	{
		RHISetPixelShaderParameter(
			PixelShader,
			Parameter.GetBufferIndex(),
			Parameter.GetBaseIndex() + BaseElementIndex * AlignedTypeSize,
			(UINT)NumBytesToSet,
			Values
			);
	}
}

/**
 * Sets the value of a shader texture parameter.
 */
FORCEINLINE void SetTextureParameter(
	FPixelShaderRHIParamRef PixelShader,
	const FShaderResourceParameter& Parameter,
	const FTexture* Texture,
	UINT ElementIndex = 0
	)
{
	if(Parameter.IsBound())
	{
		check(ElementIndex < Parameter.GetNumResources());
		Texture->LastRenderTime = GCurrentTime;
		RHISetSamplerState(
			PixelShader,
			Parameter.GetBaseIndex() + ElementIndex,
			Parameter.GetSamplerIndex() + ElementIndex,
			Texture->SamplerStateRHI,
			Texture->TextureRHI
			);
	}
}

/**
 * Sets the value of a shader texture parameter.
 */
FORCEINLINE void SetTextureParameter(
	FPixelShaderRHIParamRef PixelShader,
	const FShaderResourceParameter& Parameter,
	FSamplerStateRHIParamRef SamplerStateRHI,
	FTextureRHIParamRef TextureRHI,
	UINT ElementIndex = 0
	)
{
	if(Parameter.IsBound())
	{
		check(ElementIndex < Parameter.GetNumResources());
		RHISetSamplerState(
			PixelShader,
			Parameter.GetBaseIndex() + ElementIndex,
			Parameter.GetSamplerIndex() + ElementIndex,
			SamplerStateRHI,
			TextureRHI
			);
	}
}

/**
 *	Shader recompile groups are used to minimize shader iteration time. 
 *  Shaders return their group from their GetRecompileGroup() member function.
 *  Currently only global shaders make use of these groups.
 */
enum EShaderRecompileGroup
{
	SRG_GLOBAL_MISC_SHADOW,
	SRG_GLOBAL_BPCF_SHADOW_LOW,
	SRG_GLOBAL_BPCF_SHADOW_MEDIUM_HIGH,
	SRG_GLOBAL_MISC,
	SRG_MISC
};

class FShaderKey
{
public:

	FShaderKey() : 
		ParameterMapCRC(0)
	{}

	FShaderKey(const TArray<BYTE>& InCode, const FShaderParameterMap& InParameterMap) : 
		Code(InCode)
	{
		ParameterMapCRC = InParameterMap.GetCRC();
	}

	TArray<BYTE> Code;
	DWORD ParameterMapCRC;
};

/**
 * A compiled shader and its parameter bindings.
 */
class FShader : public FRenderResource, public FDeferredCleanupInterface
{
	friend class FShaderType;
public:

	struct CompiledShaderInitializerType
	{
		FShaderType* Type;
		FShaderTarget Target;
		const TArray<BYTE>& Code;
		const FShaderParameterMap& ParameterMap;
		UINT NumInstructions;
		CompiledShaderInitializerType(
			FShaderType* InType,
			const FShaderCompilerOutput& CompilerOutput
			):
			Type(InType),
			Target(CompilerOutput.Target),
			Code(CompilerOutput.Code),
			ParameterMap(CompilerOutput.ParameterMap),
			NumInstructions(CompilerOutput.NumInstructions)
		{}
	};

	FShader() : 
		Type(NULL), 
		NumRefs(0),
		NumResourceInitRefs(0)
	{}

	FShader(const CompiledShaderInitializerType& Initializer);
	virtual ~FShader();

	/**
	 * Can be overridden by FShader subclasses to modify their compile environment just before compilation occurs.
	 */
	static void ModifyCompilationEnvironment(EShaderPlatform Platform, FShaderCompilerEnvironment& OutEnvironment) {}

	// Serializer.
	virtual UBOOL Serialize(FArchive& Ar);

	// FRenderResource interface.
	virtual void InitRHI();
	virtual void ReleaseRHI();

	// Reference counting.
	void AddRef();
	void Release();
	virtual void FinishCleanup();

	// Resource handling from the game thread
	void BeginInit();
	void BeginRelease();

	/**
	* @return the shader's vertex shader
	*/
	const FVertexShaderRHIRef& GetVertexShader();
	/**
	* @return the shader's vertex shader
	*/
	const FPixelShaderRHIRef& GetPixelShader();

	/**
	* @return the shader's recompile group
	*/
	virtual EShaderRecompileGroup GetRecompileGroup() const
	{
		return SRG_MISC;
	}

	// Accessors.
	const FGuid& GetId() const { return Id; }
	FShaderType* GetType() const { return Type; }
	const TArray<BYTE>& GetCode() const { return Key.Code; }
	const FShaderKey& GetKey() const { return Key; }
	UINT GetNumInstructions() const { return NumInstructions; }

	/**
	 * Serializes a shader reference by GUID.
	 */
	friend FArchive& operator<<(FArchive& Ar,FShader*& Ref);

private:

	FShaderKey Key;

	FShaderTarget Target;
	FVertexShaderRHIRef VertexShader;
	FPixelShaderRHIRef PixelShader;

	/** The shader type. */
	FShaderType* Type;

	/** A unique identifier for the shader. */
	FGuid Id;

	/** The number of references to this shader. */
	mutable UINT NumRefs;

	/** The shader's element id in the shader code map. */
	FSetElementId CodeMapId;

	/** The number of instructions the shader takes to execute. */
	UINT NumInstructions;

	/** 
	 * The number of times this shader has been requested to be initialized on the game thread. 
	 * This is used to know when to release the shader's resources even when it is not being deleted.
	 */
	mutable INT NumResourceInitRefs;
};

/**
 * An object which is used to serialize/deserialize, compile, and cache a particular shader class.
 */
class FShaderType
{
public:

	typedef class FShader* (*ConstructSerializedType)();
	typedef void (*ModifyCompilationEnvironmentType)(EShaderPlatform,FShaderCompilerEnvironment&);

	/**
	* @return The global shader factory list.
	*/
	static TLinkedList<FShaderType*>*& GetTypeList();

	/**
	* @return The global shader name to type map
	*/
	static TMap<FName, FShaderType*>& GetNameToTypeMap();

	/**
	* Gets a list of FShaderTypes whose source file no longer matches what that type was compiled with
	*/
	static void GetOutdatedTypes(TArray<FShaderType*>& OutdatedShaderTypes);

	/**
	 * Minimal initialization constructor.
	 */
	FShaderType(
		const TCHAR* InName,
		const TCHAR* InSourceFilename,
		const TCHAR* InFunctionName,
		DWORD InFrequency,
		INT InMinPackageVersion,
		INT InMinLicenseePackageVersion,
		ConstructSerializedType InConstructSerializedRef,
		ModifyCompilationEnvironmentType InModifyCompilationEnvironmentRef
		):
		Name(InName),
		SourceFilename(InSourceFilename),
		FunctionName(InFunctionName),
		Frequency(InFrequency),
		MinPackageVersion(InMinPackageVersion),
		MinLicenseePackageVersion(InMinLicenseePackageVersion),
		ConstructSerializedRef(InConstructSerializedRef),
		ModifyCompilationEnvironmentRef(InModifyCompilationEnvironmentRef)
	{
		//make sure the name is shorter than the maximum serializable length
		check(appStrlen(InName) < NAME_SIZE);

		// register this shader type
		(new TLinkedList<FShaderType*>(this))->Link(GetTypeList());
		GetNameToTypeMap().Set(FName(InName), this);

		// Assign the vertex factory type the next unassigned hash index.
		static DWORD NextHashIndex = 0;
		HashIndex = NextHashIndex++;
	}

	/**
	 * Registers a shader for lookup by ID or code.
	 */
	void RegisterShader(FShader* Shader);

	/**
	 * Removes a shader from the ID and code lookup maps.
	 */
	void DeregisterShader(FShader* Shader);

	/**
	 * Finds a shader of this type with the specified output.
	 * @return NULL if no shader with the specified code was found.
	 */
	FShader* FindShaderByOutput(const FShaderCompilerOutput& Output) const;

	/**
	 * Finds a shader of this type by ID.
	 * @return NULL if no shader with the specified ID was found.
	 */
	FShader* FindShaderById(const FGuid& Id) const;

	/**
	 * Constructs a new instance of the shader type for deserialization.
	 */
	FShader* ConstructForDeserialization() const;

	// Accessors.
	DWORD GetFrequency() const 
	{ 
		return Frequency; 
	}
	INT GetMinPackageVersion() const 
	{ 
		return MinPackageVersion; 
	}
	INT GetMinLicenseePackageVersion() const
	{
		return MinLicenseePackageVersion;
	}
	const TCHAR* GetName() const 
	{ 
		return Name; 
	}
	const TCHAR* GetShaderFilename() const 
	{ 
		return SourceFilename; 
	}
	/** 
	 * Returns the number of shaders of this type.
	 *
	 * @return number of shaders in shader code map
	 */
	INT GetNumShaders() const
	{
		return ShaderCodeMap.Num();
	}

	/**
	 * Serializes a shader type reference by name.
	 */
	friend FArchive& operator<<(FArchive& Ar,FShaderType*& Ref);
	
	// Hash function.
	friend DWORD GetTypeHash(FShaderType* Ref)
	{
		return Ref ? Ref->HashIndex : 0;
	}

	/**
	* Calculates a CRC based on this shader type's source code and includes
	*/
	virtual DWORD GetSourceCRC();

	// Dynamic casts.
	virtual class FGlobalShaderType* GetGlobalShaderType() { return NULL; }
	virtual class FMaterialShaderType* GetMaterialShaderType() { return NULL; }
	virtual class FMeshMaterialShaderType* GetMeshMaterialShaderType() { return NULL; }

protected:

	/**
	 * Compiles a shader with the shader type's compilation parameters, using the provided shader environment.
	 * @param Compiler - The shader compiler to use.
	 * @param Environment - The environment to compile the shader in.
	 * @param Output - Contains the compiler output.
	 * @return True if the compilation succeeded.
	 */
	UBOOL CompileShader(EShaderPlatform Platform,const FShaderCompilerEnvironment& Environment,FShaderCompilerOutput& Output,UBOOL bSilent = FALSE);

private:
	DWORD HashIndex;
	const TCHAR* Name;
	const TCHAR* SourceFilename;
	const TCHAR* FunctionName;
	DWORD Frequency;
	INT MinPackageVersion;
	INT MinLicenseePackageVersion;

	ConstructSerializedType ConstructSerializedRef;
	ModifyCompilationEnvironmentType ModifyCompilationEnvironmentRef;

	/** A map from shader ID to shader.  A shader will be removed from it when deleted, so this doesn't need to use a TRefCountPtr. */
	TMap<FGuid,FShader*> ShaderIdMap;

	/**
	 * Functions to extract the shader code from a FShader* as a key for TSet.
	 */
	struct FShaderCodeKeyFuncs : BaseKeyFuncs<FShader*,FShaderKey,TRUE>
	{
		static const KeyType& GetSetKey(FShader* Shader)
		{
			return Shader->GetKey();
		}

		static UBOOL Matches(const KeyType& A, const KeyType& B)
		{
			return A.ParameterMapCRC == B.ParameterMapCRC && A.Code == B.Code;
		}

		static DWORD GetKeyHash(const KeyType& ShaderKey)
		{
			return appMemCrc(&ShaderKey.Code(0),ShaderKey.Code.Num()) ^ ShaderKey.ParameterMapCRC;
		}
	};

	/** A map from shader code to shader. */
	TSet<FShader*,FShaderCodeKeyFuncs> ShaderCodeMap;
};

/**
 * A shader meta type for the simplest shaders; shaders which are not material or vertex factory linked.
 * There should only a single instance of each simple shader type.
 */
class FGlobalShaderType : public FShaderType
{
public:

	typedef FShader::CompiledShaderInitializerType CompiledShaderInitializerType;
	typedef FShader* (*ConstructCompiledType)(const CompiledShaderInitializerType&);
	typedef UBOOL (*ShouldCacheType)(EShaderPlatform);

	FGlobalShaderType(
		const TCHAR* InName,
		const TCHAR* InSourceFilename,
		const TCHAR* InFunctionName,
		DWORD InFrequency,
		INT InMinPackageVersion,
		INT InMinLicenseePackageVersion,
		ConstructSerializedType InConstructSerializedRef,
		ConstructCompiledType InConstructCompiledRef,
		ModifyCompilationEnvironmentType InModifyCompilationEnvironmentRef,
		ShouldCacheType InShouldCacheRef
		):
		FShaderType(InName,InSourceFilename,InFunctionName,InFrequency,InMinPackageVersion,InMinLicenseePackageVersion,InConstructSerializedRef,InModifyCompilationEnvironmentRef),
		ConstructCompiledRef(InConstructCompiledRef),
		ShouldCacheRef(InShouldCacheRef)
	{}

	/**
	 * Compiles a shader of this type.  After compiling the shader, either returns an equivalent existing shader of this type, or constructs
	 * a new instance.
	 * @param Compiler - The shader compiler to use.
	 * @param OutErrors - Upon compilation failure, OutErrors contains a list of the errors which occured.
	 * @return NULL if the compilation failed.
	 */
	FShader* CompileShader(EShaderPlatform Platform,TArray<FString>& OutErrors);

	/**
	 * Checks if the shader type should be cached for a particular platform.
	 * @param Platform - The platform to check.
	 * @return True if this shader type should be cached.
	 */
	UBOOL ShouldCache(EShaderPlatform Platform) const
	{
		return (*ShouldCacheRef)(Platform);
	}

	/**
	* Calculates a CRC based on this shader type's source code and includes
	*/
	virtual DWORD GetSourceCRC();

	// Dynamic casting.
	virtual FGlobalShaderType* GetGlobalShaderType() { return this; }

private:
	ConstructCompiledType ConstructCompiledRef;
	ShouldCacheType ShouldCacheRef;
};

/**
 * A macro to declare a new shader type.  This should be called in the class body of the new shader type.
 * @param ShaderClass - The name of the class representing an instance of the shader type.
 * @param ShaderMetaTypeShortcut - The shortcut for the shader meta type: simple, material, meshmaterial, etc.  The shader meta type
 *	controls 
 */
#define DECLARE_SHADER_TYPE(ShaderClass,ShaderMetaTypeShortcut) \
	public: \
	typedef F##ShaderMetaTypeShortcut##ShaderType ShaderMetaType; \
	static ShaderMetaType StaticType; \
	static FShader* ConstructSerializedInstance() { return new ShaderClass(); } \
	static FShader* ConstructCompiledInstance(const ShaderMetaType::CompiledShaderInitializerType& Initializer) \
	{ return new ShaderClass(Initializer); }

/**
 * A macro to implement a shader type.
 */
#define IMPLEMENT_SHADER_TYPE(TemplatePrefix,ShaderClass,SourceFilename,FunctionName,Frequency,MinPackageVersion,MinLicenseePackageVersion) \
	TemplatePrefix \
	ShaderClass::ShaderMetaType ShaderClass::StaticType( \
		TEXT(#ShaderClass), \
		SourceFilename, \
		FunctionName, \
		Frequency, \
		Max(VER_MIN_SHADER,MinPackageVersion), \
		Max(LICENSEE_VER_MIN_SHADER,MinLicenseePackageVersion), \
		ShaderClass::ConstructSerializedInstance, \
		ShaderClass::ConstructCompiledInstance, \
		ShaderClass::ModifyCompilationEnvironment, \
		ShaderClass::ShouldCache \
		);

/**
 * FGlobalShader
 * 
 * Global shaders derive from this class to set their default recompile group as a global one
 */
class FGlobalShader : public FShader
{
	DECLARE_SHADER_TYPE(FGlobalShader,Global);
public:
	FGlobalShader() : FShader() {}

	FGlobalShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer) : FShader(Initializer) {}

	virtual EShaderRecompileGroup GetRecompileGroup() const
	{
		return SRG_GLOBAL_MISC;
	}
};

/**
 * A collection of shaders of different types, but the same meta type.
 */
template<typename ShaderMetaType>
class TShaderMap
{
public:

	/** Finds the shader with the given type.  Asserts on failure. */
	template<typename ShaderType>
	ShaderType* GetShader() const
	{
		const TRefCountPtr<FShader>* ShaderRef = Shaders.Find(&ShaderType::StaticType);
		checkf(ShaderRef != NULL && *ShaderRef != NULL, TEXT("Failed to find shader type %s"), ShaderType::StaticType.GetName());
		return (ShaderType*)(FShader*)*ShaderRef;
	}

	/** Finds the shader with the given type.  May return NULL. */
	FShader* GetShader(FShaderType* ShaderType) const
	{
		const TRefCountPtr<FShader>* ShaderRef = Shaders.Find(ShaderType);
		return ShaderRef ? (FShader*)*ShaderRef : NULL;
	}

	/** Finds the shader with the given type. */
	UBOOL HasShader(ShaderMetaType* Type) const
	{
		const TRefCountPtr<FShader>* ShaderRef = Shaders.Find(Type);
		return ShaderRef != NULL && *ShaderRef != NULL;
	}

	void Serialize(FArchive& Ar)
	{
		// Serialize the shader references by factory and GUID.
		Ar << Shaders;
	}

	void AddShader(ShaderMetaType* Type,FShader* Shader)
	{
		Shaders.Set(Type,Shader);
	}

	/**
	 * Merges OtherShaderMap's shaders
	 */
	void Merge(const TShaderMap<ShaderMetaType>* OtherShaderMap)
	{
		check(OtherShaderMap);
		TMap<FGuid,FShader*> OtherShaders;
		OtherShaderMap->GetShaderList(OtherShaders);
		for(TMap<FGuid,FShader*>::TIterator ShaderIt(OtherShaders);ShaderIt;++ShaderIt)
		{
			FShader* CurrentShader = ShaderIt.Value();
			check(CurrentShader);
			ShaderMetaType* CurrentShaderType = (ShaderMetaType*)CurrentShader->GetType();
			if (!HasShader(CurrentShaderType))
			{
				AddShader(CurrentShaderType,CurrentShader);
			}
		}
	}

	/**
	 * Removes the shader of the given type from the shader map
	 * @param Type Shader type to remove the entry for 
	 */
	void RemoveShaderType(ShaderMetaType* Type)
	{
		Shaders.Remove(Type);
	}

	/**
	 * Builds a list of the shaders in a shader map.
	 */
	void GetShaderList(TMap<FGuid,FShader*>& OutShaders) const
	{
		for(TMap<FShaderType*,TRefCountPtr<FShader> >::TConstIterator ShaderIt(Shaders);ShaderIt;++ShaderIt)
		{
			if(ShaderIt.Value())
			{
				OutShaders.Set(ShaderIt.Value()->GetId(),ShaderIt.Value());
			}
		}
	}
	
	/**
	 * Begins initializing the shaders used by the shader map.
	 */
	void BeginInit()
	{
		for(TMap<FShaderType*,TRefCountPtr<FShader> >::TConstIterator ShaderIt(Shaders);ShaderIt;++ShaderIt)
		{
			if(ShaderIt.Value())
			{
				ShaderIt.Value()->BeginInit();
			}
		}
	}

	/**
	 * Begins releasing the shaders used by the shader map.
	 */
	void BeginRelease()
	{
		for(TMap<FShaderType*,TRefCountPtr<FShader> >::TConstIterator ShaderIt(Shaders);ShaderIt;++ShaderIt)
		{
			if(ShaderIt.Value())
			{
				ShaderIt.Value()->BeginRelease();
			}
		}
	}

	/**
	 *	IsEmpty - Returns TRUE if the map is empty
	 */
	UBOOL IsEmpty()
	{
		return ((Shaders.Num() == 0) ? TRUE : FALSE);
	}

	UINT GetNumShaders()
	{
		return Shaders.Num();
	}

	/**
	 *	Empty - clears out all shaders held in the map
	 */
	void Empty()
	{
		Shaders.Empty();
	}

private:
	TMap<FShaderType*,TRefCountPtr<FShader> > Shaders;
};

/**
 * A reference which is initialized with the requested shader type from a shader map.
 */
template<typename ShaderType>
class TShaderMapRef
{
public:
	TShaderMapRef(const TShaderMap<typename ShaderType::ShaderMetaType>* ShaderIndex):
	 Shader(ShaderIndex->template GetShader<ShaderType>()) // gcc3 needs the template quantifier so it knows the < is not a less-than
	{}
	ShaderType* operator->() const
	{
		return Shader;
	}
	ShaderType* operator*() const
	{
		return Shader;
	}
private:
	ShaderType* Shader;
};

/**
 * A collection of persistent shaders.
 */
class UShaderCache : public UObject
{
	DECLARE_CLASS(UShaderCache,UObject,CLASS_Intrinsic,Engine);
private:
	/** Default constructor, private by design */
	UShaderCache() 
	{
	}

public:

	/**
	 * Constructor.
	 *
	 * @param	Platform	Platform this shader cache is for.
	 */
	UShaderCache( EShaderPlatform Platform );

	/**
	 * Flushes the shader map for a material from the platform cache.
	 * @param StaticParameters - The static parameter set identifying the material
	 * @param Platform Platform to flush.
	 */
	static void FlushId(const class FStaticParameterSet& StaticParameters, EShaderPlatform Platform);

	/**
	 * Flushes the shader map for a material from all caches.
	 * @param StaticParameters - The static parameter set identifying the material
	 */
	static void FlushId(const class FStaticParameterSet& StaticParameters);

	/**
	 * Finds a CRC stored for the given shaderType on the given platform
	 */
	static const DWORD* GetShaderTypeCRC(FShaderType* LookupShaderType, EShaderPlatform Platform);

	/**
	 * Finds a CRC stored for the given vertexFactoryType on the given platform
	 */
	static const DWORD* GetVertexFactoryTypeCRC(FVertexFactoryType* LookupVFType, EShaderPlatform Platform);

	/**
	 * Sets a CRC for the given shaderType on the given platform
	 */
	static void SetShaderTypeCRC(FShaderType* InShaderType, DWORD InCRC, EShaderPlatform Platform);

	/**
	 * Sets a CRC for the given vertexFactoryType on the given platform
	 */
	static void SetVertexFactoryTypeCRC(FVertexFactoryType* InVertexFactoryType, DWORD InCRC, EShaderPlatform Platform);

	/**
	 * Removes a FShaderType from the CRC map of all shader caches of the given platform.
	 */
	static void RemoveShaderTypeCRC(FShaderType* InShaderType, EShaderPlatform Platform);

	/**
	 * Removes a FVertexFactoryType from the CRC map of all shader caches of the given platform.
	 */
	static void RemoveVertexFactoryTypeCRC(FVertexFactoryType* InVertexFactoryType, EShaderPlatform Platform);


	/**
	 * Combines OtherCache's shaders with this one.  
	 * OtherCache has priority and will overwrite any existing shaders, otherwise they will just be added.
	 *
	 * @param OtherCache	Shader cache to merge
	 */
	void Merge(UShaderCache* OtherCache);

	/**
	 * Adds a material shader map to the cache fragment.
	 *
	 * @param MaterialShaderIndex - The shader map for the material.
	 */
	void AddMaterialShaderMap(class FMaterialShaderMap* MaterialShaderMap);

	// UObject interface.
	virtual void FinishDestroy();

	/**
	 * Presave function. Gets called once before an object gets serialized for saving.  Sorts the MaterialShaderMap
	 * maps so that shader cache serialization is deterministic.
	 */
	virtual void PreSave();
	virtual void Serialize(FArchive& Ar);

	// Accessors.
	UBOOL IsDirty() const 
	{ 
		return bDirty; 
	}

	// set the package as clean
	void MarkClean() 
	{
		bDirty = FALSE; 
	}
	// set the package as dirty
	void MarkDirty() 
	{ 
		bDirty = TRUE; 
	}

private:

	/** Map from shader type to the CRC that the shader type was compiled with */
	TMap<FShaderType*, DWORD> ShaderTypeCRCMap;

	/** Map from vertex factory type to the CRC that the shader type was compiled with */
	TMap<FVertexFactoryType*, DWORD> VertexFactoryTypeCRCMap;

	/** Map from material static parameter set to shader map.			*/
	TMap<FStaticParameterSet,TRefCountPtr<class FMaterialShaderMap> > MaterialShaderMap;
	/** Whether shader cache has been modified since the last save.	*/
	UBOOL bDirty;
	/** Platform this shader cache is for. */
	BYTE Platform;

	/**
	 * Copies over CRC entries from the ref cache if necessary,
	 * only called on the local shader cache before saving.
	 */
	void CompleteCRCMaps();
};

/**
 * Recursively populates IncludeFilenames with the include filenames from Filename
 */
extern void GetShaderIncludes(const TCHAR* Filename, TArray<FString> &IncludeFilenames, UINT DepthLimit=7);

/**
 * Calculates a CRC for the given filename if it does not already exist in the CRC cache.
 * @param Filename - shader file to CRC
 * @param CombineCRC - an existing CRC to combine the result with
 */
extern DWORD GetShaderFileCRC(const TCHAR* Filename, DWORD CombineCRC=0);

/**
 * Flushes the shader file and CRC cache.
 */
extern void FlushShaderFileCache();

/**
 * Dumps shader stats to the log.
 */
extern void DumpShaderStats();

/**
 * Makes sure all global shaders are loaded and/or compiled for the passed in platform.
 *
 * @param	Platform	Platform to verify global shaders for
 */
extern void VerifyGlobalShaders(EShaderPlatform Platform=GRHIShaderPlatform);

/**
 * Returns the reference shader cache for the passed in platform
 *
 * @param	Platform	Platform to return reference shader cache for.
 * @return	The reference shader cache for the passed in platform
 */
extern UShaderCache* GetReferenceShaderCache( EShaderPlatform Platform );

/**
 * Returns the local shader cache for the passed in platform
 *
 * @param	Platform	Platform to return local shader cache for.
 * @return	The local shader cache for the passed in platform
 */
extern UShaderCache* GetLocalShaderCache( EShaderPlatform Platform );

/**
 * Saves the local shader cache for the passed in platform.
 *
 * @param	Platform	Platform to save shader cache for.
 * @param	OverrideCacheFilename If non-NULL, then the shader cache will be saved to the given path
 */
extern void SaveLocalShaderCache( EShaderPlatform Platform, const TCHAR* OverrideCacheFilename=NULL );

/**
 * Saves all local shader caches.
 */
extern void SaveLocalShaderCaches();
/** Logs the materials compiled at load since the last call (MaterialShared.cpp). */
extern void ReportMaterialsCompiledAtLoad();
/** Loads the shipped shader cache (the known mods' materials) once a package of a player's is there. */
extern void LoadShippedShaderCache();

extern FString GetLocalShaderCacheFilename( EShaderPlatform Platform );

extern FString GetReferenceShaderCacheFilename( EShaderPlatform Platform );

/**
 * Accesses the global shader map.  This is a global TShaderMap<FGlobalShaderType> which contains an instance of each global shader type.
 *
 * @param Platform Which platform's global shader map to use
 * @return A reference to the global shader map.
 */
extern TShaderMap<FGlobalShaderType>* GetGlobalShaderMap(EShaderPlatform Platform=GRHIShaderPlatform);

/**
 * Forces a recompile of the global shaders.
 */
extern void RecompileGlobalShaders();

/**
* Recompiles the specified global shader types, and flushes their bound shader states.
*/
extern void RecompileGlobalShaders(const TArray<FShaderType*>& OutdatedShaderTypes);

/**
* Forces a recompile of only the specified group of global shaders. 
* Also invalidates global bound shader states so that the new shaders will be used.
*/
extern void RecompileGlobalShaderGroup(EShaderRecompileGroup FlushGroup);

/**
 * Finds the shader type with a given name.
 *
 * @param ShaderTypeName - The name of the shader type to find.
 * @return The shader type, or NULL if none matched.
 */
extern FShaderType* FindShaderTypeByName(const TCHAR* ShaderTypeName);

/**
 * An internal dummy pixel shader to use when the user calls RHISetPixelShader(NULL).
 */
class FNULLPixelShader : public FShader
{
	DECLARE_SHADER_TYPE(FNULLPixelShader,Global);
public:

	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return TRUE;
	}

	FNULLPixelShader( )	{ }
	FNULLPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer):
		FShader(Initializer)
	{
	}
};

/** Encapsulates scene texture shader parameter bindings. */
class FSceneTextureShaderParameters
{
public:

	/** Binds the parameters using a compiled shader's parameter map. */
	void Bind(const FShaderParameterMap& ParameterMap);

	/** Sets the scene texture parameters for the given view. */
	void Set(const FSceneView* View,FShader* PixelShader, ESamplerFilter ColorFilter=SF_Nearest) const;

	/** Serializer. */
	friend FArchive& operator<<(FArchive& Ar,FSceneTextureShaderParameters& P);

private:
	/** The SceneColorTexture parameter for materials that use SceneColor */
	FShaderResourceParameter SceneColorTextureParameter;
	/** The SceneDepthTexture parameter for materials that use SceneDepth */
	FShaderResourceParameter SceneDepthTextureParameter;
	/** Required parameter for using SceneDepthTexture on certain platforms. */
	FShaderParameter SceneDepthCalcParameter;
	/** Required parameter for using SceneColorTexture. */
	FShaderParameter ScreenPositionScaleBiasParameter;
};

/**
 * Vertex shader for rendering a single, constant color.
 */
class FOneColorVertexShader : public FGlobalShader
{
	DECLARE_SHADER_TYPE(FOneColorVertexShader,Global);
public:
	FOneColorVertexShader( )	{ }
	FOneColorVertexShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
	:	FGlobalShader( Initializer )
	{
	}

	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return TRUE;
	}
};

/**
 * Pixel shader for rendering a single, constant color.
 */
class FOneColorPixelShader : public FGlobalShader
{
	DECLARE_SHADER_TYPE(FOneColorPixelShader,Global);
public:
	FOneColorPixelShader( )	{ }
	FOneColorPixelShader(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
	:	FGlobalShader( Initializer )
	{
		ColorParameter.Bind( Initializer.ParameterMap, TEXT("DrawColor") );
	}

	// FShader interface.
	virtual UBOOL Serialize(FArchive& Ar)
	{
		UBOOL bShaderHasOutdatedParameters = FGlobalShader::Serialize(Ar);
		Ar << ColorParameter;
		return bShaderHasOutdatedParameters;
	}
	static UBOOL ShouldCache(EShaderPlatform Platform)
	{
		return TRUE;
	}

	/** The parameter to use for setting the draw Color. */
	FShaderParameter ColorParameter;
};
