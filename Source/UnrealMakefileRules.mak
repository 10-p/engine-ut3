
#
# Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
#
# This is the common rules file for platforms that use makefiles.
# The following is assumed to be set by the including makefile:
#	ROOT_PATH
#	PLATFORM
#	PLATFORM_MODULES
#	PLATFORM_GAME_MODULES - list of modules that are not compiled into the shared library
#	PLATFORM_PCHSOURCES
#	PLATFORM_SOURCEFILTER
#	PLATFORM_LIBS
#	PLATFORM_DEFINES
#	PLATFORM_DEBUG_CPPFLAGS
#	PLATFORM_RELEASE_CPPFLAGS
#	PLATFORM_FINAL_RELEASE_CPPFLAGS
#	PLATFORM_LINKERFLAGS
#	PLATFORM_INCLUDES - external include directories, NOT the Inc directories in the compiled modules
#	PLATFORM_DEPENDENCIES - extra dependencies made by the "all" target
#	GAMENAME - [EXAMPLEGAME | UTGAME | GEARGAME]
#	EXECUTABLE_NAME
#	BUILDTYPE - [debug | release | final_release | final_release_debugconsole]
#	CC
#	AR
#	RUN_GAME - a one line command to run the game on your platform
#	DEBUG_GAME - a one line command to debug the game on your platform
#	PLATFORM_POST_BUILD_STEP - optional command to run after compiling
#	NO_DEBUG_INFO - [true | false*]
#
#	@todo - have a PLATFORM_LIBDIRS, BASE_LIBDIRS or something like that

# The directories to compile for all platforms
BASE_MODULES := Core Engine GameFramework UnrealScriptTest

# The files to use to make precompiled headers
BASE_PCHSOURCES := CorePrivate.h EnginePrivate.h GameFramework.h 

BASE_GAME_MODULES := Launch 

# Set Game specific modules
ifeq ($(GAMENAME), EXAMPLEGAME)
CONTENT_DIRECTORY := ExampleGame
BASE_GAME_MODULES := $(BASE_GAME_MODULES) ExampleGame

# Insert the GameSpy settings if we have it installed
-include $(ROOT_PATH)/Development/Src/OnlineSubsystemGameSpy/makefile-inc

else
ifeq ($(GAMENAME), UTGAME)
CONTENT_DIRECTORY := UTGame
BASE_GAME_MODULES := $(BASE_GAME_MODULES) UTGame

# Insert the GameSpy settings if we have it installed
-include $(ROOT_PATH)/Development/Src/OnlineSubsystemGameSpy/makefile-inc

else
ifeq ($(GAMENAME), GEARGAME)
CONTENT_DIRECTORY := GEARGame
BASE_GAME_MODULES := $(BASE_GAME_MODULES) GearGame

# Insert the GameSpy settings if we have it installed
-include $(ROOT_PATH)/Development/Src/OnlineSubsystemGameSpy/makefile-inc

endif
endif
endif

# Standard libs to link in for all platforms
BASE_LIBS := stdc++

# Standard defines for all platforms
BASE_DEFINES :=

## -Wformat-security -Wformat
# -Wextra
# -Wextra -Wmissing-field-initializers 
# -Wold-style-cast
# -Weffc++
# -Woverloaded-virtual
# -Wsign-promo

# -Weffc++
# -Wshadow

# next up to fix:  -Wswitch-default
# waiting on novodex sdk fixes for this:  

# Standard C++ flags for debug or release builds   -Wall
# look at removing:  -fno-optimize-sibling-calls -mminimal-toc

# use for gcc 4.1.1 -fpermissive 
ifeq ($(USE_SNC), true)
BASE_CPPFLAGS := --diag_suppress=0613,0178,0817 -DPS3_SNC=1 -Xmserrors=1 \
	 --diag_suppress=1011,0382,0552
else
BASE_CPPFLAGS := -fmessage-length=0 -fshort-wchar -Wcomment -Wmissing-braces -Wparentheses -Wreorder -Wno-non-virtual-dtor -Wredundant-decls -Werror -fno-rtti -fno-exceptions
endif
#-fno-optimize-sibling-calls 

# Debug info flags
ifeq ($(NO_DEBUG_INFO), true)
DEBUG_INFO_FLAGS :=
else
DEBUG_INFO_FLAGS := -g -ggdb
endif

# Standard debug build C++ flags
ifeq ($(USE_SNC), true)
DEBUG_INFO_FLAGS := $(filter-out -g -ggdb, $(DEBUG_INFO_FLAGS))
BASE_DEBUG_CPPFLAGS := $(DEBUG_INFO_FLAGS) -D_DEBUG -DFINAL_RELEASE=0
###-Winvalid-pch 
else
BASE_DEBUG_CPPFLAGS := $(DEBUG_INFO_FLAGS) -Winvalid-pch -D_DEBUG -pipe -DFINAL_RELEASE=0
endif

# Standard release build C++ flags
BASE_RELEASE_CPPFLAGS := $(DEBUG_INFO_FLAGS) -O3 -DNDEBUG -pipe -fforce-addr -ffast-math -funroll-loops -DFINAL_RELEASE=0 -Wuninitialized -Winit-self

# Standard final release build C++ flags
BASE_FINAL_RELEASE_CPPFLAGS := $(DEBUG_INFO_FLAGS) -O3 -DNDEBUG -pipe -fforce-addr -ffast-math -funroll-loops -DFINAL_RELEASE=1 -DNO_LOGGING=1

# Standard final release debugconsole build C++ flags
BASE_FINAL_RELEASE_DEBUGCONSOLE_CPPFLAGS := $(BASE_FINAL_RELEASE_CPPFLAGS) -DFINAL_RELEASE_DEBUGCONSOLE=1

# Standard include directories, independent of the compiled modules
BASE_INCLUDES :=\
	$(ROOT_PATH)/Development/Src/Core/Inc/Epic\
	$(ROOT_PATH)/Development/Src/Core/Inc/Licensee\
	$(ROOT_PATH)/Development/External/zlib/Inc\
	$(ROOT_PATH)/Development/External/bink\
	$(ROOT_PATH)/Development/External/lzopro/include\
	$(ROOT_PATH)/Development/External/GameSpy

# Standard debug linker flags for all platforms
BASE_DEBUG_LINKERFLAGS := $(DEBUG_INFO_FLAGS)

# Standard release linker flags for all platforms
BASE_RELEASE_LINKERFLAGS := $(DEBUG_INFO_FLAGS) -Wl,--gc-sections

# Standard final release linker flags for all platforms
BASE_FINAL_RELEASE_LINKERFLAGS := -Wl,--gc-sections -Wl,-Map,$(ROOT_PATH)/Binaries/$(EXECUTABLE_NAME).map

# Global filter to strip out all windows-specific files (yes, the % is necessary)
BASE_SOURCEFILTER := %UnVcWin32.cpp %UnThreadingWindows.cpp %UnConsoleSupportContainer.cpp \
	%UnEdCoordSystem.cpp %UnPNG.cpp %UIEditor.cpp %Launch/Src/Launch.cpp %Launch/Src/LaunchMisc.cpp \
	%UnStatsNotifyProviders.cpp %UnSocketWin.cpp %UnMaterial.cpp %UnScene.cpp %FFileManagerWindows.cpp

#--------------------------------------------------------------------------------------------------

# Path to all executables
EXECUTABLE_PATH := $(ROOT_PATH)/Binaries

# All shared library directories that will be built 
MODULES := $(PLATFORM_MODULES) $(BASE_MODULES)

# All game-specific directoryies
GAME_MODULES := $(PLATFORM_GAME_MODULES) $(BASE_GAME_MODULES)

# Base name for the shared library
SHARED_LIB_BASE_NAME := $(PLATFORM)Shared
SHARED_LIB_NAME := lib$(SHARED_LIB_BASE_NAME).a

# All precompiled header sources to use
PCHSOURCES := $(BASE_PCHSOURCES) $(PLATFORM_PCHSOURCES)

# All libs to link against
LIBS := $(BASE_LIBS) $(PLATFORM_LIBS)

# All defines
DEFINES := $(BASE_DEFINES) $(PLATFORM_DEFINES) GAMENAME=$(GAMENAME) $(GAME_DEFINES)

# All include directories
INCLUDES := $(BASE_INCLUDES) $(PLATFORM_INCLUDES)

# All C++ and linker flags
DEBUG_CPPFLAGS := $(BASE_CPPFLAGS) $(BASE_DEBUG_CPPFLAGS) $(PLATFORM_DEBUG_CPPFLAGS)
RELEASE_CPPFLAGS := $(BASE_CPPFLAGS) $(BASE_RELEASE_CPPFLAGS) $(PLATFORM_RELEASE_CPPFLAGS)
FINAL_RELEASE_CPPFLAGS := $(BASE_CPPFLAGS) $(BASE_FINAL_RELEASE_CPPFLAGS) $(PLATFORM_FINAL_RELEASE_CPPFLAGS)
FINAL_RELEASE_DEBUGCONSOLE_CPPFLAGS := $(BASE_CPPFLAGS) $(BASE_FINAL_RELEASE_DEBUGCONSOLE_CPPFLAGS) $(PLATFORM_FINAL_RELEASE_CPPFLAGS)

ifeq ($(BUILDTYPE),debug)
    CPPFLAGS := $(DEBUG_CPPFLAGS)
	LINKERFLAGS := $(BASE_RELEASE_LINKERFLAGS) $(PLATFORM_LINKERFLAGS)
else
ifeq ($(BUILDTYPE),final_release)
    CPPFLAGS := $(FINAL_RELEASE_CPPFLAGS)
	LINKERFLAGS := $(BASE_FINAL_RELEASE_LINKERFLAGS) $(PLATFORM_LINKERFLAGS)
else
ifeq ($(BUILDTYPE),final_release_debugconsole)
    CPPFLAGS := $(FINAL_RELEASE_DEBUGCONSOLE_CPPFLAGS)
	LINKERFLAGS := $(BASE_FINAL_RELEASE_LINKERFLAGS) $(PLATFORM_LINKERFLAGS)
else
    CPPFLAGS := $(RELEASE_CPPFLAGS)
	LINKERFLAGS := $(BASE_RELEASE_LINKERFLAGS) $(PLATFORM_LINKERFLAGS)
endif
endif
endif

# All filters to apply
SOURCEFILTER := $(BASE_SOURCEFILTER) $(PLATFORM_SOURCEFILTER)

# Build the full executable name
EXECUTABLE := $(EXECUTABLE_PATH)/$(EXECUTABLE_NAME)

#--------------------------------------------------------------------------------------------------

# The base intermediate directory
INTERMEDIATE := ../../Intermediate

# Make the relative module directories, and paths
MODULES := $(addprefix $(ROOT_PATH)/Development/Src/, $(MODULES))
GAME_MODULES := $(addprefix $(ROOT_PATH)/Development/Src/, $(GAME_MODULES))

# Look in each module's /Src directory for .cpp files
SOURCEPATH := $(addsuffix /Src, $(MODULES) $(GAME_MODULES))

# Create a filtered list of all the source files for this platform
SOURCES := $(foreach dir, $(MODULES), $(filter-out $(SOURCEFILTER), $(wildcard $(dir)/Src/*.cpp)))
SOURCESSTRIPPED := $(notdir $(SOURCES))
GAME_SOURCES := $(foreach dir, $(GAME_MODULES), $(filter-out $(SOURCEFILTER), $(wildcard $(dir)/Src/*.cpp)))
GAME_SOURCESSTRIPPED := $(notdir $(GAME_SOURCES))

# Destination directory for objects
OBJPATH := $(INTERMEDIATE)/$(PLATFORM)/Shared/$(BUILDTYPE)$(NAMEADDON)
GAME_OBJPATH := $(INTERMEDIATE)/$(PLATFORM)/$(GAMENAME)/$(BUILDTYPE)$(NAMEADDON)
GAMESPY_OBJPATH := $(INTERMEDIATE)/$(PLATFORM)/$(GAMENAME)/$(BUILDTYPE)$(NAMEADDON)

# Replace final_release_debugconsole with frdc in order to reduce the line length
OBJPATH := $(subst final_release_debugconsole,frdc,$(OBJPATH))
GAME_OBJPATH := $(subst final_release_debugconsole,frdc,$(GAME_OBJPATH))
GAMESPY_OBJPATH := $(subst final_release_debugconsole,frdc,$(GAMESPY_OBJPATH))

# Make path to shared library
SHARED_LIB := $(OBJPATH)/$(SHARED_LIB_NAME)

# Make a list of precompiled headers to create
ifeq ($(USE_SNC), true)
PCHS := $(OBJPATH)/PS3.h.gch
ifeq ($(PCHS), $(OBJPATH)/PS3.h.gch)
CPPFLAGS := $(CPPFLAGS) --use_pch=$(PCHS)
endif
else
PCHS := $(patsubst %.h, $(OBJPATH)/%.h.gch, $(PCHSOURCES))
endif

# Include every modules /Inc directory
INCLUDES := $(INCLUDES) $(addsuffix /Inc, $(MODULES) $(GAME_MODULES))

# Set the search paths in which to look for targets and prerequisites for the different file types
vpath %.cpp $(SOURCEPATH)
vpath %.h $(INCLUDES)
vpath %.o $(OBJPATH)
vpath %.h.gch $(OBJPATH)
vpath %.c $(GAMESPY_SOURCE_PATH)

# The list of destination .o files to be created
OBJECTS := $(patsubst %.cpp, $(OBJPATH)/%.o, $(SOURCESSTRIPPED))
GAME_OBJECTS := $(patsubst %.cpp, $(GAME_OBJPATH)/%.o, $(GAME_SOURCESSTRIPPED))
GAMESPY_OBJECTS := $(patsubst %.c, $(GAME_OBJPATH)/%.o, $(GAMESPY_SOURCESSTRIPPED))

# Tack on the OBJPATH for searching for the precompiled header
INCLUDES := $(OBJPATH) $(GAME_OBJPATH) $(INCLUDES)

# Directory containing all dependency files
DEPSPATH := $(INTERMEDIATE)/$(PLATFORM)/$(GAMENAME)/depends

# Add a -l for each library
LIBS := $(addprefix -l, $(LIBS))

# Add a -D for each define
DEFINES := $(addprefix -D, $(DEFINES))

# Add a -I for each include directory
INCLUDES := $(addprefix -I, $(INCLUDES))

# assemble compile flags (CPPFLAGS is a hardcoded name understood by make)
CPPFLAGS := $(CPPFLAGS) $(DEFINES) $(INCLUDES)

CFLAGS := -x c $(filter-out -Wreorder -Wno-non-virtual-dtor -fcheck-new -fno-rtti, $(CPPFLAGS)) -ffunction-sections -fdata-sections

# settings to control build environment (using IncrediBuild or not, etc)
MAKE_PARAMS :=

ifeq ($(USE_SNC), true)
JOBS := 4
else
JOBS := 20
endif

ifeq ($(USE_IB),true)
MAKE_PARAMS := -j$(JOBS)
TOOL_WRAPPER := ..\..\..\Binaries\PS3\IBMakeWrapper
endif

# flags for making dependency files
ifeq ($(USE_SNC), true)
DEPENDS_FLAGS := -MMD
else
DEPENDS_FLAGS := -MMD -MF $(DEPSPATH)/$(*F).P -MT
endif

#--------------------------------------------------------------------------------------------------

.PHONY: all makereqdirs clean cleantemps

all:
	@echo Building $(EXECUTABLE)...
ifeq ($(PAUSE), true)
	-@$(MAKE) all_for_real
	-read -p "Press ENTER to continue..."
else
	@$(MAKE) all_for_real $(MAKE_PARAMS)
endif


all_for_real: makereqdirs $(PLATFORM_PREDEPENDENCIES) pchsync $(PLATFORM_DEPENDENCIES)

run : all
	$(RUN_GAME)

debug : all
	$(DEBUG_GAME)

makereqdirs:
ifeq ($(USE_IB),true)
	@$(TOOL_WRAPPER) mkdir $(subst /,\,$(OBJPATH)) 2> NUL
	@$(TOOL_WRAPPER) mkdir $(subst /,\,$(GAME_OBJPATH)) 2> NUL
	@$(TOOL_WRAPPER) mkdir $(subst /,\,$(DEPSPATH)) 2> NUL
else
	@mkdir -p $(OBJPATH)
	@mkdir -p $(GAME_OBJPATH)
	@mkdir -p $(DEPSPATH)
endif

#pchsync calls make on the executable (which compiles source and executable) to make sure that all pchs are generated before it compiles any source
pchsync: $(PCHS)
	@$(MAKE) $(EXECUTABLE) $(MAKE_PARAMS)

$(SHARED_LIB) : $(OBJECTS)
	@echo Creating shared library $(SHARED_LIB_NAME)
	@$(AR) $(SHARED_LIB) $(OBJECTS)


$(EXECUTABLE) : $(SHARED_LIB) $(GAME_OBJECTS) $(GAMESPY_OBJECTS)
	@echo Linking $@
	@echo $(GAME_OBJECTS) > respfile.txt	
ifneq ($(GAMESPY_OBJECTS), )
	@echo $(GAMESPY_OBJECTS) >> respfile.txt
endif
	@$(CC) @respfile.txt -L$(OBJPATH) -l$(SHARED_LIB_BASE_NAME) $(LINKERFLAGS) $(LIBS) -o $(EXECUTABLE)
ifeq ($(USE_IB),true)
	@del respfile.txt
else
	@rm respfile.txt
endif
	@$(PLATFORM_POST_BUILD_STEP)
	@echo Finished!

ifeq ($(USE_SNC), true)
$(OBJPATH)/%.h.gch :
	@echo Precompiling $(*F).h.gch from PS3PrecompiledHeader.cpp
	@$(CC) $(CPPFLAGS) --create_pch=$@ $(DEPENDS_FLAGS) -o ../../PS3PrecompiledHeader.o ../../PS3PrecompiledHeader.cpp
else
$(OBJPATH)/%.h.gch : %.h
	@echo Precompiling $(*F).h.gch from $(*F).h
	@$(CC) $(CPPFLAGS) -c -x c++-header -MMD -MF $(DEPSPATH)/$(*F).h.P -MT $@ -o $@ $<
endif

$(OBJPATH)/%.o : %.cpp
	@echo Compiling $(*F).cpp
ifeq ($(USE_SNC), true)
	@$(CC) $(CPPFLAGS) -c -x c++ -MMD -o $@ $<
else
#Removed LTO as its causing linker errors now
ifeq ($(BUILDTYPE), final_release_xxx)
	@$(CC) $(CPPFLAGS) -c -x c++ -MMD -MF $(DEPSPATH)/$(*F).P -MT $@ -o $@.xo $<
	@$(CC) -r $@.xo -o $@.yo
	@$(LTO) -o $@ $@.yo
else
	@$(CC) $(CPPFLAGS) -c -x c++ -MMD -MF $(DEPSPATH)/$(*F).P -MT $@ -o $@ $<
endif
endif

$(GAME_OBJPATH)/%.o : %.cpp
	@echo Compiling $(*F).cpp
ifeq ($(USE_SNC), true)
	@$(CC) $(CPPFLAGS) -c -x c++ -MMD -o $@ $<
else
ifeq ($(BUILDTYPE), final_release_xxx)
	@$(CC) $(CPPFLAGS) -c -x c++ -MMD -MF $(DEPSPATH)/$(*F).P -MT $@ -o $@.xo $<
	@$(CC) -r $@.xo -o $@.yo
	@$(LTO) -o $@ $@.yo
else
	@$(CC) $(CPPFLAGS) -c -x c++ -MMD -MF $(DEPSPATH)/$(*F).P -MT $@ -o $@ $<
endif
endif

$(GAMESPY_OBJPATH)/%.o : %.c
	@echo Compiling $(*F).c
ifeq ($(USE_SNC), true)
	@$(CC) $(CFLAGS) -c -x c -MMD -o $@ $<
else
ifeq ($(BUILDTYPE), final_release_xxx)
	@$(CC) $(CFLAGS) -c -x c -MMD -MF $(DEPSPATH)/$(*F).P -MT $@ -o $@.xo $<
	@$(CC) -r $@.xo -o $@.yo
	@$(LTO) -o $@ $@.yo
else
	@$(CC) $(CFLAGS) -c -x c -MMD -MF $(DEPSPATH)/$(*F).P -MT $@ -o $@ $<
endif
endif

clean:
ifeq ($(USE_IB),true)
	@echo Cleaning intermediate files (and $(EXECUTABLE))...
	@$(TOOL_WRAPPER) rmdir /s /q $(subst /,\,$(GAME_OBJPATH)) 2> NUL
	@$(TOOL_WRAPPER) rmdir /s /q $(subst /,\,$(GAMESPY_OBJPATH)) 2> NUL
	@$(TOOL_WRAPPER) rmdir /s /q $(subst /,\,$(OBJPATH)) 2> NUL
	@$(TOOL_WRAPPER) rmdir /s /q $(subst /,\,$(DEPSPATH)) 2> NUL
	@$(TOOL_WRAPPER) del /f $(subst /,\,$(EXECUTABLE)) 2> NUL
else
	rm -Rf $(GAME_OBJPATH)
	rm -Rf $(GAMESPY_OBJPATH)
	rm -Rf $(OBJPATH)
	rm -Rf $(DEPSPATH)
	rm -Rf $(EXECUTABLE)
endif

cleangame:
ifeq ($(USE_IB),true)
	@echo Cleaning game intermediate files (and $(EXECUTABLE))...
	@$(TOOL_WRAPPER) rmdir /s /q $(subst /,\,$(GAME_OBJPATH)) 2> NUL
	@$(TOOL_WRAPPER) del /f $(subst /,\,$(EXECUTABLE)) 2> NUL
else
	rm -Rf $(GAME_OBJPATH)
	rm -Rf $(EXECUTABLE)
endif

cleantemps:
	rm -fR $(foreach dir, $(MODULES), $(wildcard $(dir)/*~))
  
# include the dependency information for all .o files as well as for the SDK files
-include $(patsubst %.h, $(DEPSPATH)/%.h.P, $(PCHSOURCES))
-include $(patsubst %.cpp, $(DEPSPATH)/%.P, $(SOURCESSTRIPPED))) 
-include $(patsubst %.cpp, $(DEPSPATH)/%.P, $(GAME_SOURCESSTRIPPED))) 
