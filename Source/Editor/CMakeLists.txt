ut3_package(Editor PCH Src/EditorPrivate.h
  SOURCES
    Src/AnalyzeCookedContentCommandlet.cpp
    Src/DiffPackagesCommandlet.cpp
    Src/DragTool_BoxSelect.cpp
    Src/DragTool_Measure.cpp
    Src/Editor.cpp
    Src/EditorHeadless.cpp
    Src/FEdObjectPropagator.cpp
    Src/GroupUtils.cpp
    Src/LocalizationCommandlets.cpp
    Src/MouseDeltaTracker.cpp
    Src/PlayLevel.cpp
    Src/ScopedTransaction.cpp
    Src/StaticLightingAggregateMesh.cpp
    Src/StaticLightingTextureMapping.cpp
    Src/StaticLightingVertexMapping.cpp
    Src/TTFontImport.cpp
    Src/UAnalyzeScriptCommandlet.cpp
    Src/UBatchExportCommandlet.cpp
    Src/UBrushBuilder.cpp
    Src/UContentCommandlets.cpp
    Src/UFixAmbiguousMaterialParameters.cpp
    Src/UMakeCommandlet.cpp
    Src/UnAudioCompress.cpp
    Src/UnBsp.cpp
    Src/UnColladaAbsent.cpp
    Src/UnContentCookers.cpp
    Src/UnEdCnst.cpp
    Src/UnEdComponents.cpp
    Src/UnEdCsg.cpp
    Src/UnEdDragTools.cpp
    Src/UnEdExp.cpp
    Src/UnEdExpTerrain.cpp
    Src/UnEdFact.cpp
    Src/UnEdFactMorph.cpp
    Src/UnEdFactTerrain.cpp
    Src/UnEditor.cpp
    Src/UnEdModes.cpp
    Src/UnEdModeTools.cpp
    Src/UnEdObject.cpp
    Src/UnEdSrv.cpp
    Src/UnEdTran.cpp
    Src/UnEdViewport.cpp
    Src/UnFixupRedirectsCommandlet.cpp
    Src/UnGeom.cpp
    Src/UnGeomModifiers.cpp
    Src/UnMeshEd.cpp
    Src/UnPackageUtilities.cpp
    Src/UnParams.cpp
    Src/UnPatchCommandlets.cpp
    Src/UnPrecompileShadersCommandlet.cpp
    Src/UnScrCom.cpp
    Src/UnScrPrecom.cpp
    Src/UnShadow.cpp
    Src/UnSkelMeshEdit.cpp
    Src/UnStaticMeshEdit.cpp
    Src/UnTerrainEdit.cpp
    Src/UnVisi.cpp
    Src/UnWidget.cpp
    Src/USetMaterialUsageCommandlet.cpp
    Src/UStripSourceCommandlet.cpp
  DEPENDS Engine IpDrv vorbis
)
if(UT3_WITH_UNREALED)
  # Editor.h takes the window toolkit's headers through UnrealEd's XWindow.h
  target_link_libraries(Editor PUBLIC wxwidgets)
  # COLLADA import and export (WITH_COLLADA), with UnrealEd's dialog for what to import
  target_sources(Editor PRIVATE Src/UnColladaExporter.cpp Src/UnColladaImporter.cpp Src/UnColladaSceneGraph.cpp
    Src/UnColladaSkeletalMesh.cpp Src/UnColladaStaticMesh.cpp)
  target_link_libraries(Editor PUBLIC fcollada UnrealEd)
endif()
