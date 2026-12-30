# All Muffin test executables, registered via muffin_add_test (see MuffinTestFunctions.cmake).
# One line per test; grouped by subsystem in build order. Included from the top-level
# CMakeLists.txt after MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS is assembled.

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/MuffinTestFunctions.cmake)
# Deliberately not a normal CTest: the relocated Linux dist, a fresh D-Bus
# session and a real Fcitx service are required. Keep it explicitly buildable
# on other platforms so its use of the shared editor APIs can be verified.
add_executable(MuffinLinuxInputMethodProbe EXCLUDE_FROM_ALL tests/platform/LinuxInputMethodProbe.cpp)
target_link_libraries(MuffinLinuxInputMethodProbe PRIVATE MuffinUi)
add_test(NAME MuffinLinuxInputMethodPackagingTest
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_check_linux_input_methods.py")
muffin_add_test(NAME MuffinBatchEditTest SOURCE tests/editor/BatchEditTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
muffin_add_test(NAME MuffinMarkdownFlowTest SOURCE tests/render/MarkdownFlowTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
muffin_add_test(NAME MuffinDocumentVisualAcceptanceTest SOURCE tests/render/DocumentVisualAcceptanceTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
target_compile_definitions(MuffinDocumentVisualAcceptanceTest PRIVATE MUFFIN_VISUAL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/render-acceptance")
set_property(TEST MuffinDocumentVisualAcceptanceTest APPEND PROPERTY ENVIRONMENT_MODIFICATION "MUFFIN_VISUAL_OUTPUT=set:${CMAKE_CURRENT_BINARY_DIR}/visual-acceptance")
foreach(scale IN ITEMS 1.25 1.5)
  add_test(NAME MuffinDocumentVisualAcceptanceDpi${scale} COMMAND $<TARGET_FILE:MuffinDocumentVisualAcceptanceTest>)
  set_tests_properties(MuffinDocumentVisualAcceptanceDpi${scale} PROPERTIES
    ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};QT_SCALE_FACTOR=set:${scale};MUFFIN_VISUAL_OUTPUT=set:${CMAKE_CURRENT_BINARY_DIR}/visual-acceptance"
    RESOURCE_LOCK MuffinQtGui)
endforeach()
muffin_add_test(NAME MuffinWorkspaceFilesTest SOURCE tests/app/WorkspaceFilesTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
muffin_add_test(NAME MuffinWorkspaceSearchTest SOURCE tests/app/WorkspaceSearchTest.cpp LINK MuffinUi RESOURCE_LOCK)

muffin_add_test(NAME MuffinMermaidTextBackendTest SOURCE tests/mermaid/MermaidTextBackendTest.cpp LINK MuffinUi RESOURCE_LOCK)
set_property(TEST MuffinMermaidTextBackendTest APPEND PROPERTY ENVIRONMENT_MODIFICATION "MUFFIN_TEXT_LAYOUT_BACKEND=set:native")
add_test(NAME MuffinMermaidFractionalTextBackendTest COMMAND $<TARGET_FILE:MuffinMermaidTextBackendTest>)
set_tests_properties(MuffinMermaidFractionalTextBackendTest PROPERTIES
  ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};MUFFIN_TEXT_LAYOUT_BACKEND=set:fractional"
  RESOURCE_LOCK MuffinQtGui)

# --- perf benchmark (pure MuffinCore, no GUI lock; defaults are a fast smoke — override
#     MUFFIN_BENCH_SIZE_MB / MUFFIN_BENCH_ITERS for a real measurement run) ---
muffin_add_test(NAME MuffinTypingPerfBench SOURCE tests/perf/TypingPerfBench.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinOpenMemBench SOURCE tests/perf/OpenMemBench.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinOpenRenderMemBench SOURCE tests/perf/OpenRenderMemBench.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinLargeDocumentRoundTripTest SOURCE tests/perf/LargeDocumentRoundTripTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinResourceIncrementalLayoutTest SOURCE tests/render/ResourceIncrementalLayoutTest.cpp LINK MuffinUi EXTRA_LINK Qt6::Network EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
target_compile_definitions(MuffinResourceIncrementalLayoutTest PRIVATE MUFFIN_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}")
muffin_add_test(NAME MuffinThirdDashProbe SOURCE tests/perf/ThirdDashProbe.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinSplitAfterRuleProbe SOURCE tests/perf/SplitAfterRuleProbe.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinThematicBreakRangeProbe SOURCE tests/perf/ThematicBreakRangeProbe.cpp LINK MuffinUi RESOURCE_LOCK)

# --- parser / document (pure logic; link MuffinCore, no Qt GUI lock) ---
muffin_add_test(NAME MuffinMermaidCompatibilityTest SOURCE tests/mermaid/MermaidCompatibilityTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/preprocess-and-detect.json)
# Integration test driving the real muffin-mmdc binary (path baked in below).
muffin_add_test(NAME MuffinMmdcCliTest SOURCE tests/mermaid/MmdcCliTest.cpp LINK Qt6::Core)
set_target_properties(MuffinMmdcCliTest PROPERTIES COMPILE_DEFINITIONS "MUFFIN_MMDC_PATH=\"$<TARGET_FILE:muffin-mmdc>\"")
add_dependencies(MuffinMmdcCliTest muffin-mmdc)
muffin_add_test(NAME MuffinMermaidFlowchartParserTest SOURCE tests/mermaid/MermaidFlowchartParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/flowchart-db.json)
muffin_add_test(NAME MuffinMermaidFlowchartDifferentialFuzzTest SOURCE tests/mermaid/MermaidFlowchartDifferentialFuzzTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/flowchart-differential-fuzz.json)
muffin_add_test(NAME MuffinMermaidParserErrorTest SOURCE tests/mermaid/MermaidParserErrorTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/flowchart-errors.json)
muffin_add_test(NAME MuffinMermaidSecurityTest SOURCE tests/mermaid/MermaidSecurityTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinMermaidFuzzTest SOURCE tests/mermaid/MermaidFuzzTest.cpp LINK MuffinCore)
set_tests_properties(MuffinMermaidFuzzTest PROPERTIES RUN_SERIAL TRUE)
muffin_add_test(NAME MuffinMermaidRenderCacheTest SOURCE tests/mermaid/MermaidRenderCacheTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidDiagramErrorTest SOURCE tests/mermaid/MermaidDiagramErrorTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSvgExportTest SOURCE tests/mermaid/MermaidSvgExportTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui Qt6::Svg FIXTURE tests/fixtures/mermaid/mermaid-theme-css.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidConfigEffectMatrixTest SOURCE tests/mermaid/MermaidConfigEffectMatrixTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/config-effect-matrix.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRemainingParityTest SOURCE tests/mermaid/MermaidRemainingParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/remaining-parity.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidErrorDiagramTest SOURCE tests/mermaid/MermaidErrorDiagramTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/error-diagram.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidThemeCssTest SOURCE tests/mermaid/MermaidThemeCssTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/mermaid-theme-css.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSceneCullingTest SOURCE tests/mermaid/MermaidSceneCullingTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderMermaidBlockTest SOURCE tests/render/RenderMermaidBlockTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidFlowchartLayoutTest SOURCE tests/mermaid/MermaidFlowchartLayoutTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/flowchart-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidDagreLayoutTest SOURCE tests/mermaid/MermaidDagreLayoutTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/flowchart-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidDagreSnapshotTest SOURCE tests/mermaid/MermaidDagreSnapshotTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/flowchart-geometry.json RESOURCE_LOCK)
# MuffinMermaidDagreLayoutTest (tests/mermaid/MermaidDagreLayoutTest.cpp) is the
# milestone-C acceptance gate for layoutFlowchartNodesDagre; temporarily
# registered while debugging the remaining cases (compound-crossing mirror,
# self-edge). Skips compound-crossing via pendingNative.
muffin_add_test(NAME MuffinMermaidGraphTest SOURCE tests/mermaid/MermaidGraphTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinMermaidShapeRegistryTest SOURCE tests/mermaid/MermaidShapeRegistryTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinMermaidThemeTest SOURCE tests/mermaid/MermaidThemeTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/flowchart-theme.json)
muffin_add_test(NAME MuffinMermaidFlowStyleResolveTest SOURCE tests/mermaid/MermaidFlowStyleResolveTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/flowchart-style-cascade.json)
muffin_add_test(NAME MuffinMermaidFlowchartSceneTest SOURCE tests/mermaid/MermaidFlowchartSceneTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/flowchart-scene.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidFlowchartAnimationTest SOURCE tests/mermaid/MermaidFlowchartAnimationTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidGoldenPixelTest SOURCE tests/mermaid/MermaidGoldenPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/golden-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidFlowchartSvgStructuralTest SOURCE tests/mermaid/MermaidFlowchartSvgStructuralTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/golden-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidFlowchartElkFallbackTest SOURCE tests/mermaid/MermaidFlowchartElkFallbackTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/flowchart-elk.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidFlowchartLabelOracleTest SOURCE tests/mermaid/MermaidFlowchartLabelOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/flowchart-label.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidFlowchartCoverageMatrixTest SOURCE tests/mermaid/MermaidFlowchartCoverageMatrixTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/flowchart-db.json)
muffin_add_test(NAME MuffinMermaidTextLayoutAuditTest SOURCE tests/mermaid/MermaidTextLayoutAuditTest.cpp LINK MuffinCore FIXTURE src/mermaid/flowchart/FlowLabel.cpp)
muffin_add_test(NAME MuffinMermaidRoughOpsTest SOURCE tests/mermaid/MermaidRoughOpsTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/rough-ops.json)
muffin_add_test(NAME MuffinMermaidSequenceParserTest SOURCE tests/mermaid/MermaidSequenceParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/sequence-db.json)
muffin_add_test(NAME MuffinMermaidClassParserTest SOURCE tests/mermaid/MermaidClassParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/class-db.json)
muffin_add_test(NAME MuffinMermaidErGrammarTest SOURCE tests/mermaid/MermaidErGrammarTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/er-grammar.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidStateUpstreamContractTest SOURCE tests/mermaid/MermaidStateUpstreamContractTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/state-db.json)
muffin_add_test(NAME MuffinMermaidStateDifferentialFuzzTest SOURCE tests/mermaid/MermaidStateDifferentialFuzzTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/state-differential-fuzz.json)
muffin_add_test(NAME MuffinMermaidStateSceneTest SOURCE tests/mermaid/MermaidStateSceneTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/state-db.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidStateLayoutOracleTest SOURCE tests/mermaid/MermaidStateLayoutOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/state-layout.json RESOURCE_LOCK)
# Windows-only: the gate checks MSVC incremental-build staleness via
# MuffinCore.lib/MuffinUi.lib and *.exe artifacts that carry platform-specific
# names (macOS/Linux produce .a/.so and extensionless test binaries), so
# registering it there would fail on artifacts it can never find.
if(WIN32)
  muffin_add_test(NAME MuffinBuildFreshnessTest SOURCE tests/mermaid/MermaidBuildFreshnessTest.cpp LINK Qt6::Core)
  target_compile_definitions(MuffinBuildFreshnessTest PRIVATE
      MUFFIN_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
      MUFFIN_BUILD_MANIFEST="${MUFFIN_FRESHNESS_MANIFEST}")
endif()
muffin_add_test(NAME MuffinMermaidStateLinkStyleTest SOURCE tests/mermaid/MermaidStateLinkStyleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidStateSvgStructuralTest SOURCE tests/mermaid/MermaidStateSvgStructuralTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/state-layout.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidStatePixelTest SOURCE tests/mermaid/MermaidStatePixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/state-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidClassDifferentialFuzzTest SOURCE tests/mermaid/MermaidClassDifferentialFuzzTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/class-differential-fuzz.json)
muffin_add_test(NAME MuffinMermaidClassLayoutOracleTest SOURCE tests/mermaid/MermaidClassLayoutOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/class-layout.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidClassSceneOracleTest SOURCE tests/mermaid/MermaidClassSceneOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/class-layout.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidClassLinkStyleTest SOURCE tests/mermaid/MermaidClassLinkStyleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidClassGeometryOracleTest SOURCE tests/mermaid/MermaidClassGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/class-geometry.json RESOURCE_LOCK)
# The same comparison over the seeded random corpus.
muffin_add_test(NAME MuffinMermaidClassGeometryFuzzTest SOURCE tests/mermaid/MermaidClassGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/class-geometry-fuzz.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRequirementGeometryOracleTest SOURCE tests/mermaid/MermaidRequirementGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/requirement-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRequirementPixelTest SOURCE tests/mermaid/MermaidRequirementPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/requirement-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRequirementParserTest SOURCE tests/mermaid/MermaidRequirementParserTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinMermaidRequirementGrammarTest SOURCE tests/mermaid/MermaidRequirementGrammarTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/requirement-grammar.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRequirementStyleTest SOURCE tests/mermaid/MermaidRequirementStyleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRequirementTextStyleTest SOURCE tests/mermaid/MermaidRequirementTextStyleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRequirementColorIndexTest SOURCE tests/mermaid/MermaidRequirementColorIndexTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidPieParserTest SOURCE tests/mermaid/MermaidPieParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/pie-grammar.json)
muffin_add_test(NAME MuffinMermaidPieGeometryOracleTest SOURCE tests/mermaid/MermaidPieGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/pie-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidPiePixelTest SOURCE tests/mermaid/MermaidPiePixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/pie-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidPieThemeWiringTest SOURCE tests/mermaid/MermaidPieThemeWiringTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidQuadrantParserTest SOURCE tests/mermaid/MermaidQuadrantParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/quadrant-grammar.json)
muffin_add_test(NAME MuffinMermaidQuadrantGeometryOracleTest SOURCE tests/mermaid/MermaidQuadrantGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/quadrant-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidQuadrantPixelTest SOURCE tests/mermaid/MermaidQuadrantPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/quadrant-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidQuadrantThemeWiringTest SOURCE tests/mermaid/MermaidQuadrantThemeWiringTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidJourneyParserTest SOURCE tests/mermaid/MermaidJourneyParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/journey-grammar.json)
muffin_add_test(NAME MuffinMermaidJourneyGeometryOracleTest SOURCE tests/mermaid/MermaidJourneyGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/journey-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidJourneyPixelTest SOURCE tests/mermaid/MermaidJourneyPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/journey-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidJourneyEdgeParityTest SOURCE tests/mermaid/MermaidJourneyEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRadarParserTest SOURCE tests/mermaid/MermaidRadarParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/radar-grammar.json)
muffin_add_test(NAME MuffinMermaidRadarGeometryOracleTest SOURCE tests/mermaid/MermaidRadarGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/radar-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRadarPixelTest SOURCE tests/mermaid/MermaidRadarPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/radar-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRadarEdgeParityTest SOURCE tests/mermaid/MermaidRadarEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/radar-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidXYChartParserTest SOURCE tests/mermaid/MermaidXYChartParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/xychart-grammar.json)
muffin_add_test(NAME MuffinMermaidXYChartGeometryOracleTest SOURCE tests/mermaid/MermaidXYChartGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/xychart-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidXYChartPixelTest SOURCE tests/mermaid/MermaidXYChartPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/xychart-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidXYChartEdgeParityTest SOURCE tests/mermaid/MermaidXYChartEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/xychart-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidTimelineParserTest SOURCE tests/mermaid/MermaidTimelineParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/timeline-grammar.json)
muffin_add_test(NAME MuffinMermaidTimelineGeometryOracleTest SOURCE tests/mermaid/MermaidTimelineGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/timeline-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidTimelinePixelTest SOURCE tests/mermaid/MermaidTimelinePixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/timeline-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidTimelineEdgeParityTest SOURCE tests/mermaid/MermaidTimelineEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/timeline-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidPacketParserTest SOURCE tests/mermaid/MermaidPacketParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/packet-grammar.json)
muffin_add_test(NAME MuffinMermaidPacketGeometryOracleTest SOURCE tests/mermaid/MermaidPacketGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/packet-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidPacketPixelTest SOURCE tests/mermaid/MermaidPacketPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/packet-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidPacketEdgeParityTest SOURCE tests/mermaid/MermaidPacketEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/packet-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidKanbanParserTest SOURCE tests/mermaid/MermaidKanbanParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/kanban-grammar.json)
muffin_add_test(NAME MuffinMermaidKanbanGeometryOracleTest SOURCE tests/mermaid/MermaidKanbanGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/kanban-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidKanbanPixelTest SOURCE tests/mermaid/MermaidKanbanPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/kanban-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidKanbanEdgeParityTest SOURCE tests/mermaid/MermaidKanbanEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/kanban-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidMindmapParserTest SOURCE tests/mermaid/MermaidMindmapParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/mindmap-grammar.json)
muffin_add_test(NAME MuffinMermaidMindmapGeometryOracleTest SOURCE tests/mermaid/MermaidMindmapGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/mindmap-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidMindmapPixelTest SOURCE tests/mermaid/MermaidMindmapPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/mindmap-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidMindmapEdgeParityTest SOURCE tests/mermaid/MermaidMindmapEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/mindmap-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidGitGraphParserTest SOURCE tests/mermaid/MermaidGitGraphParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/gitgraph-grammar.json)
muffin_add_test(NAME MuffinMermaidGitGraphGeometryOracleTest SOURCE tests/mermaid/MermaidGitGraphGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/gitgraph-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidGitGraphEdgeParityTest SOURCE tests/mermaid/MermaidGitGraphEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/gitgraph-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidGitGraphPixelTest SOURCE tests/mermaid/MermaidGitGraphPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/gitgraph-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidC4ParserTest SOURCE tests/mermaid/MermaidC4ParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/c4-grammar.json)
muffin_add_test(NAME MuffinMermaidC4GeometryOracleTest SOURCE tests/mermaid/MermaidC4GeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/c4-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidC4EdgeParityTest SOURCE tests/mermaid/MermaidC4GeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/c4-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidC4PixelTest SOURCE tests/mermaid/MermaidC4PixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/c4-pixel/manifest.json RESOURCE_LOCK)

muffin_add_test(NAME MuffinMermaidRailroadParserTest SOURCE tests/mermaid/MermaidRailroadParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/railroad-grammar.json)
muffin_add_test(NAME MuffinMermaidRailroadGeometryOracleTest SOURCE tests/mermaid/MermaidRailroadGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/railroad-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRailroadEdgeParityTest SOURCE tests/mermaid/MermaidRailroadGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/railroad-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidRailroadPixelTest SOURCE tests/mermaid/MermaidRailroadPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/railroad-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidGanttParserTest SOURCE tests/mermaid/MermaidGanttParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/gantt-grammar.json)
muffin_add_test(NAME MuffinMermaidGanttGeometryOracleTest SOURCE tests/mermaid/MermaidGanttGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/gantt-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidGanttPixelTest SOURCE tests/mermaid/MermaidGanttPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/gantt-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidGanttEdgeParityTest SOURCE tests/mermaid/MermaidGanttEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/gantt-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidInfoParserTest SOURCE tests/mermaid/MermaidInfoParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/info-grammar.json)
muffin_add_test(NAME MuffinMermaidInfoGeometryOracleTest SOURCE tests/mermaid/MermaidInfoGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/info-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidInfoPixelTest SOURCE tests/mermaid/MermaidInfoPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/info-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidInfoEdgeParityTest SOURCE tests/mermaid/MermaidInfoEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidTreeViewParserTest SOURCE tests/mermaid/MermaidTreeViewParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/treeview-grammar.json)
muffin_add_test(NAME MuffinMermaidTreeViewGeometryOracleTest SOURCE tests/mermaid/MermaidTreeViewGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/treeview-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidTreeViewEdgeParityTest SOURCE tests/mermaid/MermaidTreeViewEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/treeview-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidTreeViewPixelTest SOURCE tests/mermaid/MermaidTreeViewPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/treeview-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidEventModelingParserTest SOURCE tests/mermaid/MermaidEventModelingParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/eventmodeling-grammar.json)
muffin_add_test(NAME MuffinMermaidEventModelingGeometryOracleTest SOURCE tests/mermaid/MermaidEventModelingGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/eventmodeling-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidEventModelingPixelTest SOURCE tests/mermaid/MermaidEventModelingPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/eventmodeling-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidEventModelingEdgeParityTest SOURCE tests/mermaid/MermaidEventModelingEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/eventmodeling-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidIshikawaParserTest SOURCE tests/mermaid/MermaidIshikawaParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/ishikawa-grammar.json)
muffin_add_test(NAME MuffinMermaidIshikawaGeometryOracleTest SOURCE tests/mermaid/MermaidIshikawaGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/ishikawa-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidIshikawaPixelTest SOURCE tests/mermaid/MermaidIshikawaPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/ishikawa-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidIshikawaEdgeParityTest SOURCE tests/mermaid/MermaidIshikawaEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/ishikawa-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidVennParserTest SOURCE tests/mermaid/MermaidVennParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/venn-grammar.json)
muffin_add_test(NAME MuffinMermaidVennLayoutTest SOURCE tests/mermaid/MermaidVennLayoutTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/venn-geometry.json)
muffin_add_test(NAME MuffinMermaidVennGeometryOracleTest SOURCE tests/mermaid/MermaidVennGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/venn-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidVennPixelTest SOURCE tests/mermaid/MermaidVennPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/venn-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidVennEdgeParityTest SOURCE tests/mermaid/MermaidVennEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/venn-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSankeyParserTest SOURCE tests/mermaid/MermaidSankeyParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/sankey-grammar.json)
muffin_add_test(NAME MuffinMermaidSankeyGeometryOracleTest SOURCE tests/mermaid/MermaidSankeyGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/sankey-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSankeyPixelTest SOURCE tests/mermaid/MermaidSankeyPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/sankey-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSankeyEdgeParityTest SOURCE tests/mermaid/MermaidSankeyEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/sankey-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidTreemapParserTest SOURCE tests/mermaid/MermaidTreemapParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/treemap-grammar.json)
muffin_add_test(NAME MuffinMermaidTreemapGeometryOracleTest SOURCE tests/mermaid/MermaidTreemapGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/treemap-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidTreemapPixelTest SOURCE tests/mermaid/MermaidTreemapPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/treemap-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidTreemapEdgeParityTest SOURCE tests/mermaid/MermaidTreemapEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/treemap-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidCynefinParserTest SOURCE tests/mermaid/MermaidCynefinParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/cynefin-grammar.json)
muffin_add_test(NAME MuffinMermaidCynefinGeometryOracleTest SOURCE tests/mermaid/MermaidCynefinGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/cynefin-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidCynefinPixelTest SOURCE tests/mermaid/MermaidCynefinPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/cynefin-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidCynefinEdgeParityTest SOURCE tests/mermaid/MermaidCynefinEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/cynefin-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidWardleyParserTest SOURCE tests/mermaid/MermaidWardleyParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/wardley-grammar.json)
muffin_add_test(NAME MuffinMermaidWardleyGeometryOracleTest SOURCE tests/mermaid/MermaidWardleyGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/wardley-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidWardleyPixelTest SOURCE tests/mermaid/MermaidWardleyPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/wardley-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidWardleyEdgeParityTest SOURCE tests/mermaid/MermaidWardleyEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/wardley-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidArchitectureParserTest SOURCE tests/mermaid/MermaidArchitectureParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/architecture-grammar.json)
muffin_add_test(NAME MuffinMermaidArchitectureGeometryOracleTest SOURCE tests/mermaid/MermaidArchitectureGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/architecture-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidArchitecturePixelTest SOURCE tests/mermaid/MermaidArchitecturePixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/architecture-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidArchitectureEdgeParityTest SOURCE tests/mermaid/MermaidArchitectureEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/architecture-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidBlockParserTest SOURCE tests/mermaid/MermaidBlockParserTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/block-grammar.json)
muffin_add_test(NAME MuffinMermaidBlockGeometryOracleTest SOURCE tests/mermaid/MermaidBlockGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/block-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidBlockPixelTest SOURCE tests/mermaid/MermaidBlockPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/block-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidBlockEdgeParityTest SOURCE tests/mermaid/MermaidBlockEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/block-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSwimlaneParserTest SOURCE tests/mermaid/MermaidSwimlaneParserTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/swimlane-grammar.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSwimlaneGeometryOracleTest SOURCE tests/mermaid/MermaidSwimlaneGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/swimlane-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSwimlanePixelTest SOURCE tests/mermaid/MermaidSwimlanePixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/swimlane-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSwimlaneEdgeParityTest SOURCE tests/mermaid/MermaidSwimlaneEdgeParityTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/swimlane-config.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidStateGeometryOracleTest SOURCE tests/mermaid/MermaidStateGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/state-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidStateGeometryFuzzTest SOURCE tests/mermaid/MermaidStateGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/state-geometry-fuzz.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSequenceGeometryOracleTest SOURCE tests/mermaid/MermaidSequenceGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/sequence-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidErGeometryOracleTest SOURCE tests/mermaid/MermaidErGeometryOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/er-geometry.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidErTextOracleTest SOURCE tests/mermaid/MermaidErTextOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/er-text.json)
muffin_add_test(NAME MuffinMermaidErRoughOracleTest SOURCE tests/mermaid/MermaidErRoughOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/er-rough.json)
muffin_add_test(NAME MuffinMermaidErPixelTest SOURCE tests/mermaid/MermaidErPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/er-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidErStyleTest SOURCE tests/mermaid/MermaidErStyleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidClassPixelTest SOURCE tests/mermaid/MermaidClassPixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/class-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidClassSvgStructuralTest SOURCE tests/mermaid/MermaidClassSvgStructuralTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/class-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidClassCoverageMatrixTest SOURCE tests/mermaid/MermaidClassCoverageMatrixTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/class-db.json)
muffin_add_test(NAME MuffinMermaidSequenceDifferentialFuzzTest SOURCE tests/mermaid/MermaidSequenceDifferentialFuzzTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/sequence-differential-fuzz.json)
muffin_add_test(NAME MuffinMermaidSequenceLayoutOracleTest SOURCE tests/mermaid/MermaidSequenceLayoutOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/sequence-layout.json)
muffin_add_test(NAME MuffinMermaidSequenceLabelOracleTest SOURCE tests/mermaid/MermaidSequenceLabelOracleTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/sequence-label.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidMathFontContractTest SOURCE tests/mermaid/MermaidMathFontContractTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidMathMlCssBoxTest SOURCE tests/mermaid/MermaidMathMlCssBoxTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/mathml-css-box.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidMathMlOperationFuzzTest SOURCE tests/mermaid/MermaidMathMlOperationFuzzTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
# This test asserts a wall-clock performance budget; other tests must not
# consume its CPU allowance while the operation corpus is being measured.
set_tests_properties(MuffinMermaidMathMlOperationFuzzTest PROPERTIES RUN_SERIAL TRUE)
muffin_add_test(NAME MuffinMermaidSequenceMathCacheTest SOURCE tests/mermaid/MermaidSequenceMathCacheTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
set_tests_properties(MuffinMermaidMathMlOperationFuzzTest MuffinMermaidSequenceMathCacheTest
    PROPERTIES RUN_SERIAL TRUE)
set_tests_properties(MuffinMermaidMathFontContractTest MuffinMermaidMathMlCssBoxTest MuffinMermaidMathMlOperationFuzzTest
    PROPERTIES LABELS "mermaid;math-font-oracle")
muffin_add_test(NAME MuffinMermaidSequencePixelTest SOURCE tests/mermaid/MermaidSequencePixelTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/sequence-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSequenceSvgStructuralTest SOURCE tests/mermaid/MermaidSequenceSvgStructuralTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui FIXTURE tests/fixtures/mermaid/sequence-pixel/manifest.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSequenceAlignTest SOURCE tests/mermaid/MermaidSequenceAlignTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidFlowLabelWeightTest SOURCE tests/mermaid/MermaidFlowLabelWeightTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidFlowLabelTypographyTest SOURCE tests/mermaid/MermaidFlowLabelTypographyTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSequenceWeightTest SOURCE tests/mermaid/MermaidSequenceWeightTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Gui RESOURCE_LOCK)
muffin_add_test(NAME MuffinMermaidSequenceCoverageMatrixTest SOURCE tests/mermaid/MermaidSequenceCoverageMatrixTest.cpp LINK MuffinCore FIXTURE tests/fixtures/mermaid/sequence-db.json)
muffin_add_test(NAME MuffinMermaidDagreCompoundTest SOURCE tests/mermaid/MermaidDagreCompoundTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinParserBasicTest      SOURCE tests/parser/ParserBasicTest.cpp      LINK MuffinCore)
muffin_add_test(NAME MuffinVirtualEmptyParagraphTest SOURCE tests/parser/VirtualEmptyParagraphTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinParserAllocationTest SOURCE tests/parser/ParserAllocationTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinParserDefinitionTest SOURCE tests/parser/ParserDefinitionTest.cpp LINK MuffinCore
  FIXTURE tests/fixtures/parser/cmark-footnote-oracle.json)
add_executable(MuffinCmarkCompatibilityOracle
  tests/parser/CmarkCompatibilityMain.cpp tests/parser/CmarkFootnoteCompatibility.cpp
  tests/parser/CmarkAutolinkCompatibility.cpp)
target_include_directories(MuffinCmarkCompatibilityOracle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cmark-gfm/src
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cmark-gfm/extensions
  ${CMAKE_CURRENT_BINARY_DIR}/third_party/cmark-gfm/src)
target_link_libraries(MuffinCmarkCompatibilityOracle PRIVATE Qt6::Core
  libcmark-gfm-extensions_static libcmark-gfm_static)
target_compile_definitions(MuffinCmarkCompatibilityOracle PRIVATE
  CMARK_GFM_STATIC_DEFINE CMARK_GFM_EXTENSIONS_STATIC_DEFINE)
target_compile_definitions(MuffinParserDefinitionTest PRIVATE
  MUFFIN_CMARK_ORACLE_PATH="$<TARGET_FILE:MuffinCmarkCompatibilityOracle>")
add_dependencies(MuffinParserDefinitionTest MuffinCmarkCompatibilityOracle)
muffin_add_test(NAME MuffinParserMathCodeTest   SOURCE tests/parser/ParserMathCodeTest.cpp   LINK MuffinCore)
muffin_add_test(NAME MuffinPieceTableTest       SOURCE tests/document/PieceTableTest.cpp     LINK MuffinCore)
muffin_add_test(NAME MuffinTextStatsTest        SOURCE tests/document/TextStatsTest.cpp      LINK MuffinCore)
muffin_add_test(NAME MuffinInlineTextSharingTest SOURCE tests/document/InlineTextSharingTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinRelativeOffsetTest   SOURCE tests/parser/RelativeOffsetTest.cpp   LINK MuffinCore)
muffin_add_test(NAME MuffinRelativeOffsetOracleTest SOURCE tests/parser/RelativeOffsetOracleTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinOutlineBuilderTest   SOURCE tests/document/OutlineBuilderTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinOutlineModelTest     SOURCE tests/app/OutlineModelTest.cpp         LINK MuffinUi)
muffin_add_test(NAME MuffinImageSyntaxOpsTest   SOURCE tests/document/ImageSyntaxOpsTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinFilePathOpsLinkTest  SOURCE tests/io/FilePathOpsLinkTest.cpp     LINK MuffinUi)
muffin_add_test(NAME MuffinFilePathOpsRenameTest SOURCE tests/io/FilePathOpsRenameTest.cpp LINK MuffinUi)
muffin_add_test(NAME MuffinFileControllerFormatTest SOURCE tests/io/FileControllerFormatTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinMarkdownParseOptionsTest SOURCE tests/document/MarkdownParseOptionsTest.cpp EXTRA_SOURCES src/app/MarkdownSettings.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinAlertBoxParseTest       SOURCE tests/document/AlertBoxParseTest.cpp       LINK MuffinCore)
muffin_add_test(NAME MuffinHighlightParseTest      SOURCE tests/document/HighlightParseTest.cpp      LINK MuffinCore)
muffin_add_test(NAME MuffinSubscriptSuperscriptParseTest SOURCE tests/document/SubscriptSuperscriptParseTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinDraftRecoveryTest SOURCE tests/app/DraftRecoveryTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinDocumentSessionAsyncParseTest SOURCE tests/document/DocumentSessionAsyncParseTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinDocumentSessionFileWatchTest SOURCE tests/document/DocumentSessionFileWatchTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinAtomicFileWriteTest SOURCE tests/io/AtomicFileWriteTest.cpp LINK Qt6::Core
  EXTRA_SOURCES tests/AtomicFileWrite.h)
muffin_add_test(NAME MuffinAtomicWriteTest SOURCE tests/io/AtomicWriteTest.cpp LINK MuffinCore)

# --- render (link MuffinUi, take the render_smoke fixture, lock the GUI) ---
muffin_add_test(NAME MuffinRenderThemeTest            SOURCE tests/render/RenderThemeTest.cpp            LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK DISABLED_ON APPLE)
muffin_add_test(NAME MuffinRenderIncrementalTest      SOURCE tests/render/RenderIncrementalTest.cpp      LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK)
muffin_add_test(NAME MuffinEditorViewRefreshTest      SOURCE tests/render/EditorViewRefreshTest.cpp      LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderListMarkerTest       SOURCE tests/render/RenderListMarkerTest.cpp       LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderInlineProjectionTest SOURCE tests/render/RenderInlineProjectionTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_EMOJI_QRC} FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK)
# Normally sub-second. Bound startup, subtests and teardown so a hang cannot
# hold MuffinQtGui and block the rest of the render suite indefinitely.
set_tests_properties(MuffinRenderInlineProjectionTest PROPERTIES TIMEOUT 60)
muffin_add_test(NAME MuffinRenderInlineGeometryTest   SOURCE tests/render/RenderInlineGeometryTest.cpp   LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderInlineHitTestTest    SOURCE tests/render/RenderInlineHitTest.cpp        LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderMathLayoutTest       SOURCE tests/render/RenderMathLayoutTest.cpp       LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK DISABLED_ON APPLE)
muffin_add_test(NAME MuffinRenderMathGeometryTest     SOURCE tests/render/RenderMathGeometryTest.cpp     LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK DISABLED_ON APPLE)
muffin_add_test(NAME MuffinRenderMathAuditTest        SOURCE tests/render/RenderMathAuditTest.cpp        LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK DISABLED_ON APPLE)
muffin_add_test(NAME MuffinMathParserStackTest        SOURCE tests/render/MathParserStackTest.cpp        LINK MuffinCore EXTRA_LINK Qt6::Gui)
muffin_add_test(NAME MuffinRenderMathFunctions1Test   SOURCE tests/render/RenderMathFunctions1Test.cpp   LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK DISABLED_ON APPLE)
muffin_add_test(NAME MuffinRenderMathFunctions2Test   SOURCE tests/render/RenderMathFunctions2Test.cpp   LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK DISABLED_ON APPLE)
muffin_add_test(NAME MuffinRenderHtmlLayoutTest       SOURCE tests/render/RenderHtmlLayoutTest.cpp       LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderHtmlPaintTest        SOURCE tests/render/RenderHtmlPaintTest.cpp        LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderTreeSitterTest       SOURCE tests/render/RenderTreeSitterTest.cpp       LINK MuffinUi FIXTURE tests/fixtures/render_smoke.md RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderHeadingFitContentTest SOURCE tests/render/RenderHeadingFitContentTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderHeadingPseudoTest SOURCE tests/render/RenderHeadingPseudoTest.cpp LINK MuffinUi RESOURCE_LOCK)
target_compile_definitions(MuffinRenderHeadingPseudoTest PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}" MUFFIN_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}")
muffin_add_test(NAME MuffinRenderHeadingCounterTest SOURCE tests/render/HeadingCounterTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderTableOfContentsTest SOURCE tests/render/TableOfContentsTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderLazyShiftGeometryTest SOURCE tests/render/LazyShiftGeometryTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderInlineHitTestBidiTest SOURCE tests/render/InlineHitTestBidiTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderTableBackgroundTest SOURCE tests/render/TableBackgroundTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderHeadingPillTest SOURCE tests/render/RenderHeadingPillTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderLetterSpacingTest SOURCE tests/render/RenderLetterSpacingTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderInlineCodeBoxTest SOURCE tests/render/RenderInlineCodeBoxTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderImageDataUriTest SOURCE tests/render/RenderImageDataUriTest.cpp LINK MuffinUi EXTRA_SOURCES src/icons.qrc RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderLinkBeforeFlowTest SOURCE tests/render/RenderLinkBeforeFlowTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinRenderMathLineHeightTest SOURCE tests/render/RenderMathLineHeightTest.cpp LINK MuffinUi RESOURCE_LOCK DISABLED_ON APPLE)
muffin_add_test(NAME MuffinRenderMathLinkBeforeOffsetTest SOURCE tests/render/RenderMathLinkBeforeOffsetTest.cpp LINK MuffinUi RESOURCE_LOCK DISABLED_ON APPLE)

# --- export (link MuffinUi; pure logic under QCoreApplication, no GUI lock) ---
muffin_add_test(NAME MuffinHtmlExporterTest   SOURCE tests/export/HtmlExporterTest.cpp   LINK MuffinUi)
muffin_add_test(NAME MuffinExportOptionsTest SOURCE tests/export/ExportOptionsTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinPandocRunnerTest   SOURCE tests/export/PandocRunnerTest.cpp   LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinMarkdownHtmlSerializerTest SOURCE tests/projection/MarkdownHtmlSerializerTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_EMOJI_QRC} RESOURCE_LOCK)

# --- theme CSS mapper (link MuffinUi; pure logic under QCoreApplication, no GUI lock) ---
muffin_add_test(NAME MuffinCssComputedStyleEngineTest SOURCE tests/theme/CssComputedStyleEngineTest.cpp LINK MuffinUi)
muffin_add_test(NAME MuffinDocumentStyleConformanceTest SOURCE tests/theme/DocumentStyleConformanceTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
target_compile_definitions(MuffinDocumentStyleConformanceTest PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
muffin_add_test(NAME MuffinTypographyConformanceTest SOURCE tests/theme/TypographyConformanceTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
target_compile_definitions(MuffinTypographyConformanceTest PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}" MUFFIN_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}")
muffin_add_test(NAME MuffinRealThemeRegressionTest SOURCE tests/theme/RealThemeRegressionTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
muffin_add_test(NAME MuffinRealThemeBrowserGeometryTest SOURCE tests/theme/RealThemeBrowserGeometryTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinTextLayoutTest SOURCE tests/render/TextLayoutTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinFractionalTextLayoutTest SOURCE tests/render/TextLayoutTest.cpp LINK MuffinUi RESOURCE_LOCK)
set_property(TEST MuffinTextLayoutTest APPEND PROPERTY ENVIRONMENT_MODIFICATION "MUFFIN_TEXT_LAYOUT_BACKEND=set:native")
set_property(TEST MuffinFractionalTextLayoutTest APPEND PROPERTY ENVIRONMENT_MODIFICATION "MUFFIN_TEXT_LAYOUT_BACKEND=set:fractional")
set(_text_fixture_fonts)
foreach(_font abyss han latex-regular latex-bold latex-italic latex-bolditalic)
  set(_native "${CMAKE_CURRENT_BINARY_DIR}/text-fixture-fonts/${_font}.ttf")
  add_custom_command(OUTPUT "${_native}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prepare_theme_fonts.py"
      --input "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/theme/fonts/${_font}.woff2" --output "${_native}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/theme/fonts/${_font}.woff2"
      "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prepare_theme_fonts.py" VERBATIM)
  list(APPEND _text_fixture_fonts "${_native}")
endforeach()
add_custom_target(muffin_text_fixture_fonts DEPENDS ${_text_fixture_fonts})
foreach(_text_test MuffinTextLayoutTest MuffinFractionalTextLayoutTest)
  add_dependencies(${_text_test} muffin_text_fixture_fonts)
endforeach()
target_compile_definitions(MuffinRealThemeRegressionTest PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
if(UNIX AND NOT APPLE AND EXISTS "/etc/fonts/fonts.conf")
  set_property(TEST MuffinTypographyConformanceTest APPEND PROPERTY ENVIRONMENT_MODIFICATION
    "FONTCONFIG_FILE=set:/etc/fonts/fonts.conf" "FONTCONFIG_PATH=set:/etc/fonts")
endif()
muffin_add_test(NAME MuffinCssFlexLayoutTest SOURCE tests/theme/CssFlexLayoutTest.cpp LINK MuffinUi RESOURCE_LOCK)
target_compile_definitions(MuffinCssFlexLayoutTest PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
muffin_add_test(NAME MuffinCssGridLayoutTest SOURCE tests/theme/CssGridLayoutTest.cpp LINK MuffinUi RESOURCE_LOCK)
target_compile_definitions(MuffinCssGridLayoutTest PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
muffin_add_test(NAME MuffinInlineSemanticContentTest SOURCE tests/theme/InlineSemanticContentTest.cpp LINK MuffinUi RESOURCE_LOCK)
foreach(_browser_layout_test MuffinCssFlexLayoutTest MuffinCssGridLayoutTest MuffinRenderHeadingPseudoTest MuffinRenderLinkBeforeFlowTest MuffinRealThemeBrowserGeometryTest MuffinTextLayoutTest MuffinFractionalTextLayoutTest MuffinInlineSemanticContentTest)
  muffin_use_theme_fonts(${_browser_layout_test})
  target_compile_definitions(${_browser_layout_test} PRIVATE MUFFIN_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}")
  target_compile_definitions(${_browser_layout_test} PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  if(UNIX AND NOT APPLE AND EXISTS "/etc/fonts/fonts.conf")
    # Scope this oracle's matching environment to the tests that require it.
    # Unrelated raster fixtures keep their established font environment.
    set_property(TEST ${_browser_layout_test} APPEND PROPERTY ENVIRONMENT_MODIFICATION
      "FONTCONFIG_FILE=set:/etc/fonts/fonts.conf" "FONTCONFIG_PATH=set:/etc/fonts")
  endif()
endforeach()
# The classes and `mdtype` Typora themes select, on the shared style tree.
muffin_add_test(NAME MuffinTyporaHostSemanticsTest SOURCE tests/theme/TyporaHostSemanticsTest.cpp LINK MuffinUi RESOURCE_LOCK)
# CSS text-indent against Chromium used geometry, and the selectors of issue #33.
muffin_add_test(NAME MuffinTextIndentConformanceTest SOURCE tests/theme/TextIndentConformanceTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_use_theme_fonts(MuffinTextIndentConformanceTest)
target_compile_definitions(MuffinTextIndentConformanceTest PRIVATE MUFFIN_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}"
  MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
if(UNIX AND NOT APPLE AND EXISTS "/etc/fonts/fonts.conf")
  set_property(TEST MuffinTextIndentConformanceTest APPEND PROPERTY ENVIRONMENT_MODIFICATION
    "FONTCONFIG_FILE=set:/etc/fonts/fonts.conf" "FONTCONFIG_PATH=set:/etc/fonts")
endif()
# Opt-in diagnostic: compare actual Qt font backends without changing the
# editor's layout device. Its JSON and raster output belong in build/.
add_executable(MuffinFontBackendProbe EXCLUDE_FROM_ALL scripts/font_backend_probe.cpp)
target_link_libraries(MuffinFontBackendProbe PRIVATE MuffinUi)
add_executable(MuffinThemePerformanceProbe EXCLUDE_FROM_ALL scripts/theme_performance_probe.cpp ${MUFFIN_THEMES_QRC})
target_link_libraries(MuffinThemePerformanceProbe PRIVATE MuffinUi)
muffin_use_theme_fonts(MuffinThemePerformanceProbe)
target_compile_definitions(MuffinThemePerformanceProbe PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
muffin_add_test(NAME MuffinHighDpiCssEffectsCompatibilityTest SOURCE tests/theme/CssEffectsCompatibilityTest.cpp LINK MuffinUi
  FIXTURE tests/fixtures/theme/effects-browser.json RESOURCE_LOCK)
set_property(TEST MuffinHighDpiCssEffectsCompatibilityTest APPEND PROPERTY ENVIRONMENT_MODIFICATION "QT_SCALE_FACTOR=set:1.25")
muffin_add_test(NAME MuffinFontMappingCompatibilityTest SOURCE tests/theme/FontMappingCompatibilityTest.cpp LINK MuffinUi
  FIXTURE tests/fixtures/theme/font-mapping-browser.json RESOURCE_LOCK)
muffin_add_test(NAME MuffinFractionalFontMappingCompatibilityTest SOURCE tests/theme/FontMappingCompatibilityTest.cpp LINK MuffinUi
  FIXTURE tests/fixtures/theme/font-mapping-browser.json RESOURCE_LOCK)
foreach(_font_mapping_test MuffinFontMappingCompatibilityTest MuffinFractionalFontMappingCompatibilityTest)
  target_compile_definitions(${_font_mapping_test} PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  if(UNIX AND NOT APPLE AND EXISTS "/etc/fonts/fonts.conf")
    set_property(TEST ${_font_mapping_test} APPEND PROPERTY ENVIRONMENT_MODIFICATION
      "FONTCONFIG_FILE=set:/etc/fonts/fonts.conf" "FONTCONFIG_PATH=set:/etc/fonts")
  endif()
endforeach()
set_property(TEST MuffinFractionalFontMappingCompatibilityTest APPEND PROPERTY ENVIRONMENT_MODIFICATION "MUFFIN_TEXT_LAYOUT_BACKEND=set:fractional")
muffin_add_test(NAME MuffinCssThemeMapperTest SOURCE tests/theme/CssThemeMapperTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} FIXTURE tests/fixtures/theme/mist-blue.css)
muffin_add_test(NAME MuffinThemeLoadingTest SOURCE tests/theme/ThemeLoadingTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
set_tests_properties(MuffinThemeLoadingTest PROPERTIES TIMEOUT 60)
muffin_add_test(NAME MuffinThemeAccessibilityTest SOURCE tests/theme/ThemeAccessibilityTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC})
muffin_add_test(NAME MuffinTypographyOverridesTest SOURCE tests/theme/TypographyOverridesTest.cpp LINK MuffinUi
  EXTRA_SOURCES ${MUFFIN_THEMES_QRC} src/app/PreferencesPage.cpp src/app/PrefsAppearancePage.cpp RESOURCE_LOCK)
muffin_add_test(NAME MuffinVlookFancyCompatibilityTest SOURCE tests/theme/VlookFancyCompatibilityTest.cpp LINK MuffinUi
  FIXTURE tests/fixtures/theme/vlook-fancy-dark/vlook-fancy-dark.css RESOURCE_LOCK)
muffin_add_test(NAME MuffinCssSupportsTest SOURCE tests/theme/CssSupportsTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinCssCompatibilityReportTest SOURCE tests/theme/CssCompatibilityReportTest.cpp LINK MuffinCore
  FIXTURE tests/fixtures/theme/vlook-fancy-dark/vlook-fancy-dark.css)
target_compile_definitions(MuffinCssCompatibilityReportTest PRIVATE MUFFIN_THEME_REPORT_PATH="$<TARGET_FILE:muffin-theme-report>")
add_dependencies(MuffinCssCompatibilityReportTest muffin-theme-report)
muffin_add_test(NAME MuffinThemePaintCompatibilityTest SOURCE tests/theme/ThemePaintCompatibilityTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinCssBackgroundCompatibilityTest SOURCE tests/theme/CssBackgroundCompatibilityTest.cpp LINK MuffinUi
  FIXTURE tests/fixtures/theme/background-browser.json EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
muffin_add_test(NAME MuffinCssEffectsCompatibilityTest SOURCE tests/theme/CssEffectsCompatibilityTest.cpp LINK MuffinUi
  FIXTURE tests/fixtures/theme/effects-browser.json RESOURCE_LOCK)

# --- image subsystem (link MuffinUi; pure logic under QCoreApplication, no GUI lock) ---
muffin_add_test(NAME MuffinImageInsertionPolicyTest  SOURCE tests/image/ImageInsertionPolicyTest.cpp  LINK MuffinUi)
muffin_add_test(NAME MuffinImageFileOpsMoveTest       SOURCE tests/image/ImageFileOpsMoveTest.cpp       LINK MuffinUi)
muffin_add_test(NAME MuffinCustomCommandUploaderTest SOURCE tests/image/CustomCommandUploaderTest.cpp LINK MuffinUi)
muffin_add_test(NAME MuffinImageDecoderTest          SOURCE tests/image/ImageDecoderTest.cpp          LINK MuffinUi)

# --- editor view (link MuffinUi, lock the GUI; no fixture arg) ---
muffin_add_test(NAME MuffinEditorViewProjectionSourceTest SOURCE tests/render/EditorViewProjectionSourceTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinEditorViewProjectionMappingTest SOURCE tests/render/EditorViewProjectionMappingTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinEditorViewHitTestTest    SOURCE tests/render/EditorViewHitTestTest.cpp    LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinLiteralEditingGeometryTest SOURCE tests/render/LiteralEditingGeometryTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK SYNTHETIC_IME)
set_property(TEST MuffinLiteralEditingGeometryTest APPEND PROPERTY ENVIRONMENT_MODIFICATION "MUFFIN_TEXT_LAYOUT_BACKEND=set:native")
add_test(NAME MuffinFractionalLiteralEditingGeometryTest COMMAND $<TARGET_FILE:MuffinLiteralEditingGeometryTest>)
set_tests_properties(MuffinFractionalLiteralEditingGeometryTest PROPERTIES
  ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};MUFFIN_TEXT_LAYOUT_BACKEND=set:fractional"
  RESOURCE_LOCK MuffinQtGui)
muffin_add_test(NAME MuffinEditorViewTaskCheckboxTest SOURCE tests/render/EditorViewTaskCheckboxTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinEditorViewSelectionTest  SOURCE tests/render/EditorViewSelectionTest.cpp  LINK MuffinUi RESOURCE_LOCK SYNTHETIC_IME)
muffin_add_test(NAME MuffinEditorViewLayoutTest     SOURCE tests/render/EditorViewLayoutTest.cpp     LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinViewportResizeTest SOURCE tests/render/ViewportResizeTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinCssPaintInteractionTest SOURCE tests/render/CssPaintInteractionTest.cpp LINK MuffinUi RESOURCE_LOCK)
if(UNIX AND NOT APPLE AND EXISTS "/etc/fonts/fonts.conf")
  set_property(TEST MuffinCssPaintInteractionTest APPEND PROPERTY ENVIRONMENT_MODIFICATION
    "FONTCONFIG_FILE=set:/etc/fonts/fonts.conf" "FONTCONFIG_PATH=set:/etc/fonts")
endif()
set_property(TEST MuffinViewportResizeTest APPEND PROPERTY ENVIRONMENT_MODIFICATION "MUFFIN_TEXT_LAYOUT_BACKEND=set:native")
add_test(NAME MuffinLazyViewportResizeTest COMMAND $<TARGET_FILE:MuffinViewportResizeTest>)
set_tests_properties(MuffinLazyViewportResizeTest PROPERTIES
  ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};QT_QPA_PLATFORM=set:minimal;MUFFIN_TEXT_LAYOUT_BACKEND=set:fractional"
  RESOURCE_LOCK MuffinQtGui)

# --- editor input / controller ---
muffin_add_test(NAME MuffinEditorCoreTest              SOURCE tests/editor/EditorCoreTest.cpp              LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinSourceLineHeightIndexTest   SOURCE tests/editor/SourceLineHeightIndexTest.cpp   LINK MuffinUi)
muffin_add_test(NAME MuffinImageResizeTest             SOURCE tests/editor/ImageResizeTest.cpp            LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinEditorStyleClipboardTest    SOURCE tests/editor/EditorStyleClipboardTest.cpp    LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinEditPipelineTest            SOURCE tests/editor/EditPipelineTest.cpp            LINK MuffinUi RESOURCE_LOCK
  EXTRA_SOURCES src/app/RenderCommandFacade.cpp)
muffin_add_test(NAME MuffinEditPipelineAuditTest        SOURCE tests/editor/EditPipelineAuditTest.cpp        LINK MuffinCore)
target_compile_definitions(MuffinEditPipelineAuditTest PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
muffin_add_test(NAME MuffinEditorCodeFenceSelectionTest SOURCE tests/editor/EditorCodeFenceSelectionTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputTextEditingTest        SOURCE tests/editor/InputTextEditingTest.cpp        LINK MuffinUi RESOURCE_LOCK SYNTHETIC_IME)
muffin_add_test(NAME MuffinInputParagraphTest          SOURCE tests/editor/InputParagraphTest.cpp          LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputUndoSelectionTest      SOURCE tests/editor/InputUndoSelectionTest.cpp      LINK MuffinUi RESOURCE_LOCK SYNTHETIC_IME)
muffin_add_test(NAME MuffinInputListTabTest            SOURCE tests/editor/InputListTabTest.cpp            LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinListEditingSequenceTest SOURCE tests/editor/ListEditingSequenceTest.cpp LINK MuffinUi RESOURCE_LOCK SYNTHETIC_IME)
muffin_add_test(NAME MuffinInputIndentSizeTest         SOURCE tests/editor/InputIndentSizeTest.cpp         LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputMarkdownDefaultsTest   SOURCE tests/editor/InputMarkdownDefaultsTest.cpp   LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputShiftTabDedentTest     SOURCE tests/editor/InputShiftTabDedentTest.cpp     LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputAlignIndentTest        SOURCE tests/editor/InputAlignIndentTest.cpp        LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputAutoPairTest           SOURCE tests/editor/InputAutoPairTest.cpp          LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinEmojiTriggerTest            SOURCE tests/editor/EmojiTriggerTest.cpp           LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinSmoothPolishTest            SOURCE tests/editor/SmoothPolishTest.cpp           LINK MuffinUi EXTRA_LINK Qt6::Test EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
muffin_add_test(NAME MuffinOrderedListMarkerCursorTest SOURCE tests/editor/OrderedListMarkerCursorTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputLazyBlockTest          SOURCE tests/editor/InputLazyBlockTest.cpp          LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinBackspaceEmptyListItemTest  SOURCE tests/editor/BackspaceEmptyListItemTest.cpp  LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinBackspaceTrailingCaretTest  SOURCE tests/editor/BackspaceTrailingCaretTest.cpp  LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinThematicBreakEditTest       SOURCE tests/editor/ThematicBreakEditTest.cpp       LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinBackspaceEmptyParagraphTest SOURCE tests/editor/BackspaceEmptyParagraphTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputDeleteRangeTest        SOURCE tests/editor/InputDeleteRangeTest.cpp        LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinWordBoundaryTest            SOURCE tests/editor/WordBoundaryTest.cpp            LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinIcuWordBoundaryTest         SOURCE tests/editor/IcuWordBoundaryTest.cpp         LINK MuffinUi)
muffin_add_test(NAME MuffinIcuRuntimeTest SOURCE tests/editor/IcuRuntimeTest.cpp LINK MuffinUi)
muffin_add_test(NAME MuffinInputWordNavTest            SOURCE tests/editor/InputWordNavTest.cpp            LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputPageNavTest            SOURCE tests/editor/InputPageNavTest.cpp            LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinTableTabNavTest             SOURCE tests/editor/TableTabNavTest.cpp             LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinFocusEscapeTest             SOURCE tests/editor/FocusEscapeTest.cpp             LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputMethodGeometryTest SOURCE tests/editor/InputMethodGeometryTest.cpp LINK MuffinUi EXTRA_LINK Qt6::Test RESOURCE_LOCK SYNTHETIC_IME)
muffin_add_test(NAME MuffinVirtualSourceEditTest       SOURCE tests/editor/VirtualSourceEditTest.cpp       LINK MuffinUi RESOURCE_LOCK SYNTHETIC_IME)
target_link_libraries(MuffinVirtualSourceEditTest PRIVATE Qt6::Test)
# Offscreen's QPlatformDrag always returns IgnoreAction. Minimal runs Qt's
# real drag loop so selection gestures and drop/cancel events can be exercised.
add_test(NAME MuffinSourceSelectionDragTest COMMAND $<TARGET_FILE:MuffinVirtualSourceEditTest> --selection-drag)
set_tests_properties(MuffinSourceSelectionDragTest PROPERTIES
  ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};QT_QPA_PLATFORM=set:minimal"
  RESOURCE_LOCK MuffinQtGui)
add_dependencies(MuffinVirtualSourceEditTest muffin_text_fixture_fonts)
muffin_use_theme_fonts(MuffinVirtualSourceEditTest)
target_compile_definitions(MuffinVirtualSourceEditTest PRIVATE MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}" MUFFIN_BINARY_DIR="${CMAKE_CURRENT_BINARY_DIR}")
if(UNIX AND NOT APPLE AND EXISTS "/etc/fonts/fonts.conf")
  set_property(TEST MuffinVirtualSourceEditTest APPEND PROPERTY ENVIRONMENT_MODIFICATION
    "FONTCONFIG_FILE=set:/etc/fonts/fonts.conf" "FONTCONFIG_PATH=set:/etc/fonts")
endif()
muffin_add_test(NAME MuffinEditorAccessibleTest        SOURCE tests/editor/EditorAccessibleTest.cpp        LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinSourceEditorBackendDeleteTest SOURCE tests/app/SourceEditorBackendDeleteTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinDocumentSearchTest             SOURCE tests/editor/DocumentSearchTest.cpp       LINK MuffinUi)
muffin_add_test(NAME MuffinInputLiteralMergeTest       SOURCE tests/editor/InputLiteralMergeTest.cpp       LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinCodeFenceCommitCursorTest   SOURCE tests/editor/CodeFenceCommitCursorTest.cpp   LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputBlockEditingTest       SOURCE tests/editor/InputBlockEditingTest.cpp       LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputBlockquoteTypingTest   SOURCE tests/editor/InputBlockquoteTypingTest.cpp   LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinInputDefinitionHeadingTest  SOURCE tests/editor/InputDefinitionHeadingTest.cpp  LINK MuffinUi RESOURCE_LOCK)

# --- block commands ---
muffin_add_test(NAME MuffinParagraphHeadingTest     SOURCE tests/commands/ParagraphHeadingTest.cpp     LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinParagraphBlockInsertTest SOURCE tests/commands/ParagraphBlockInsertTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinParagraphMarkdownDefaultsTest SOURCE tests/commands/ParagraphMarkdownDefaultsTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinParagraphToggleBlockTest SOURCE tests/commands/ParagraphToggleBlockTest.cpp LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinParagraphToggleUndoTest  SOURCE tests/commands/ParagraphToggleUndoTest.cpp  LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinParagraphTaskToggleTest  SOURCE tests/commands/ParagraphTaskToggleTest.cpp  LINK MuffinUi RESOURCE_LOCK)

# --- blocks / controllers (pure-logic controller tests link MuffinUi but never spin up a GUI,
#     so they omit RESOURCE_LOCK and stay parallel; the two that do render take the lock) ---
muffin_add_test(NAME MuffinTableModelOpsTest       SOURCE tests/blocks/TableModelOpsTest.cpp       LINK MuffinUi)
muffin_add_test(NAME MuffinTableControllerTest     SOURCE tests/blocks/TableControllerTest.cpp     LINK MuffinUi)
muffin_add_test(NAME MuffinTableCellEditingTest    SOURCE tests/blocks/TableCellEditingTest.cpp    LINK MuffinUi)
muffin_add_test(NAME MuffinCodeFenceControllerTest SOURCE tests/blocks/CodeFenceControllerTest.cpp LINK MuffinUi)
muffin_add_test(NAME MuffinCodeFenceScrollControllerTest SOURCE tests/blocks/CodeFenceScrollControllerTest.cpp LINK MuffinUi)
muffin_add_test(NAME MuffinMathBlockControllerTest SOURCE tests/blocks/MathBlockControllerTest.cpp LINK MuffinUi)
muffin_add_test(NAME MuffinHtmlBlockControllerTest SOURCE tests/blocks/HtmlBlockControllerTest.cpp LINK MuffinUi)
muffin_add_test(NAME MuffinBlockStructureTest SOURCE tests/document/BlockStructureTest.cpp LINK MuffinCore)
muffin_add_test(NAME MuffinBlockHandleTest SOURCE tests/editor/BlockHandleTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK SYNTHETIC_IME)
# This test drags a block at a viewport edge and reads the clipboard back right
# after a block copy. On a desktop platform both depend on session-wide state:
# any other window taking the foreground delivers WindowDeactivate, which
# cancels a drag by design, and any other process clearing the system clipboard
# empties the read-back. Keep every variant on a hermetic platform, where
# neither the window activation nor the clipboard can change from outside.
set_property(TEST MuffinBlockHandleTest APPEND PROPERTY ENVIRONMENT_MODIFICATION "QT_QPA_PLATFORM=set:offscreen")
foreach(_block_scale 1.25 1.5)
  add_test(NAME MuffinBlockHandleDpi${_block_scale} COMMAND $<TARGET_FILE:MuffinBlockHandleTest>)
  set_tests_properties(MuffinBlockHandleDpi${_block_scale} PROPERTIES
    ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};QT_QPA_PLATFORM=set:offscreen;QT_SCALE_FACTOR=set:${_block_scale}"
    RESOURCE_LOCK MuffinQtGui)
endforeach()
add_test(NAME MuffinLazyBlockHandleTest COMMAND $<TARGET_FILE:MuffinBlockHandleTest>)
set_tests_properties(MuffinLazyBlockHandleTest PROPERTIES
  ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};QT_QPA_PLATFORM=set:minimal"
  RESOURCE_LOCK MuffinQtGui)
muffin_add_test(NAME MuffinHtmlSanitizerTest       SOURCE tests/blocks/HtmlSanitizerTest.cpp       LINK MuffinUi)
muffin_add_test(NAME MuffinBlockTableUndoTest      SOURCE tests/blocks/BlockTableUndoTest.cpp      LINK MuffinUi RESOURCE_LOCK)
muffin_add_test(NAME MuffinBlockCodeFrontMatterTest SOURCE tests/blocks/BlockCodeFrontMatterTest.cpp LINK MuffinUi RESOURCE_LOCK)

# --- diagnostics ---
muffin_add_test(NAME MuffinPerfFileLoggerTest SOURCE tests/diagnostics/PerfFileLoggerTest.cpp LINK MuffinCore)

# --- app ---
if(APPLE)
  muffin_add_test(NAME MuffinMacUpdateTest SOURCE tests/app/MacUpdateTest.cpp LINK MuffinUi)
endif()
muffin_add_test(NAME MuffinApplicationPathsTest SOURCE tests/app/ApplicationPathsTest.cpp LINK MuffinCore)
add_test(NAME MuffinPortablePackagingTest COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_portable_packaging.py")
muffin_add_test(NAME MuffinApplicationInstanceTest SOURCE tests/app/ApplicationInstanceTest.cpp LINK MuffinCore EXTRA_LINK Qt6::Network
  EXTRA_SOURCES src/app/ApplicationInstance.cpp src/app/ApplicationInstance.h)
target_include_directories(MuffinApplicationInstanceTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

# Exercise the actual window and command bindings. Omit main()/platform packaging resources
# and dictionaries; this fixture neither launches the app nor checks spelling.
get_target_property(_tab_test_app_sources Muffin SOURCES)
list(FILTER _tab_test_app_sources INCLUDE REGEX "^src/app/.*\\.(cpp|h)$")
muffin_add_test(NAME MuffinDocumentTabsTest SOURCE tests/app/DocumentTabsTest.cpp LINK MuffinUi
  EXTRA_LINK Qt6::Test Qt6::Svg Qt6::PrintSupport Qt6::Concurrent
  EXTRA_SOURCES ${_tab_test_app_sources} tests/app/WindowsUpdateTest.cpp tests/app/SplitViewTest.cpp
    tests/app/CommandTableTest.cpp src/icons.qrc $<TARGET_OBJECTS:MuffinTranslations> ${MUFFIN_THEMES_QRC} ${MUFFIN_HELP_QRC} ${MUFFIN_EMOJI_QRC}
  RESOURCE_LOCK SYNTHETIC_IME)
if(WIN32)
  target_link_libraries(MuffinDocumentTabsTest PRIVATE bcrypt msi.lib)
endif()
foreach(scale IN ITEMS 1 1.25 1.5 2)
  add_test(NAME MuffinChromeAppearanceDpi${scale} COMMAND $<TARGET_FILE:MuffinDocumentTabsTest> --chrome-appearance)
  set_tests_properties(MuffinChromeAppearanceDpi${scale} PROPERTIES
    ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};QT_QPA_PLATFORM=set:offscreen;QT_SCALE_FACTOR=set:${scale}"
    RESOURCE_LOCK MuffinQtGui)
endforeach()
add_test(NAME MuffinWindowsUpdateTest COMMAND $<TARGET_FILE:MuffinDocumentTabsTest> --windows-update)
set_tests_properties(MuffinWindowsUpdateTest PROPERTIES
  ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};QT_QPA_PLATFORM=set:minimal"
  RESOURCE_LOCK MuffinQtGui)
target_compile_definitions(MuffinDocumentTabsTest PRIVATE MUFFIN_VERSION="${MUFFIN_EFFECTIVE_VERSION}")
add_test(NAME MuffinLazySessionViewTest COMMAND $<TARGET_FILE:MuffinDocumentTabsTest> --session-view-state)
add_test(NAME MuffinSplitViewTest COMMAND $<TARGET_FILE:MuffinDocumentTabsTest> --split-view)
set_tests_properties(MuffinSplitViewTest PROPERTIES
  ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};QT_QPA_PLATFORM=set:minimal"
  RESOURCE_LOCK MuffinQtGui)
add_test(NAME MuffinCommandTableTest COMMAND $<TARGET_FILE:MuffinDocumentTabsTest> --command-table)
set_tests_properties(MuffinCommandTableTest PROPERTIES
  ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};QT_QPA_PLATFORM=set:offscreen"
  RESOURCE_LOCK MuffinQtGui)
set_tests_properties(MuffinLazySessionViewTest PROPERTIES
  ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS};QT_QPA_PLATFORM=set:minimal;MUFFIN_TEXT_LAYOUT_BACKEND=set:fractional"
  RESOURCE_LOCK MuffinQtGui)

muffin_isolate_synthetic_ime(
  MuffinFractionalLiteralEditingGeometryTest MuffinSourceSelectionDragTest
  MuffinBlockHandleDpi1.25 MuffinBlockHandleDpi1.5 MuffinLazyBlockHandleTest
  MuffinLazySessionViewTest MuffinSplitViewTest)

# Manual native-window benchmark. It exercises the actual app bindings but is
# excluded from normal builds/CTest: desktop exposure and latency are diagnostic.
add_executable(MuffinDelimiterPerformanceProbe EXCLUDE_FROM_ALL scripts/delimiter_performance_probe.cpp)
target_link_libraries(MuffinDelimiterPerformanceProbe PRIVATE MuffinCore)
add_executable(MuffinAstPerformanceProbe EXCLUDE_FROM_ALL scripts/ast_performance_probe.cpp)
target_link_libraries(MuffinAstPerformanceProbe PRIVATE MuffinCore)
add_executable(MuffinTexturePhaseProbe EXCLUDE_FROM_ALL scripts/texture_phase_probe.cpp ${MUFFIN_THEMES_QRC})
target_link_libraries(MuffinTexturePhaseProbe PRIVATE MuffinUi)
add_executable(MuffinCmarkPerformanceProbe EXCLUDE_FROM_ALL
  scripts/cmark_performance_probe.cpp scripts/cmark_stage_profile.c scripts/cmark_autolink_profile.c)
# Only the standalone diagnostic sees these two coarse phase hooks. The
# application's ordinary cmark archive remains uninstrumented.
set(_cmark_blocks_path "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cmark-gfm/src/blocks.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_cmark_blocks_path}")
file(READ "${_cmark_blocks_path}" _cmark_profiled_blocks)
foreach(_cmark_phase inlines footnotes)
  if(_cmark_phase STREQUAL "inlines")
    set(_cmark_call "process_inlines(parser, parser->refmap, parser->options);")
    set(_cmark_stage 0)
  else()
    set(_cmark_call "process_footnotes(parser);")
    set(_cmark_stage 1)
  endif()
  string(FIND "${_cmark_profiled_blocks}" "${_cmark_call}" _cmark_call_at)
  if(_cmark_call_at LESS 0)
    message(FATAL_ERROR "cmark diagnostic hook needs updating: ${_cmark_phase}")
  endif()
  string(REPLACE "${_cmark_call}"
    "{ muffin_probe_stage_begin(${_cmark_stage}); ${_cmark_call} muffin_probe_stage_end(${_cmark_stage}); }"
    _cmark_profiled_blocks "${_cmark_profiled_blocks}")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/cmark-profiled-blocks.inc" CONTENT "${_cmark_profiled_blocks}")
unset(_cmark_profiled_blocks)
set(_cmark_autolink_path "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cmark-gfm/extensions/autolink.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_cmark_autolink_path}")
file(READ "${_cmark_autolink_path}" _cmark_profiled_autolink)
foreach(_cmark_hook "postprocess_text(parser, node);" "node = cmark_iter_get_node(iter);")
  string(FIND "${_cmark_profiled_autolink}" "${_cmark_hook}" _cmark_hook_at)
  if(_cmark_hook_at LESS 0)
    message(FATAL_ERROR "cmark autolink diagnostic hook needs updating: ${_cmark_hook}")
  endif()
endforeach()
string(REPLACE "postprocess_text(parser, node);" "muffin_autolink_text(parser, node);"
  _cmark_profiled_autolink "${_cmark_profiled_autolink}")
string(REPLACE "node = cmark_iter_get_node(iter);" "node = cmark_iter_get_node(iter); muffin_autolink_visit();"
  _cmark_profiled_autolink "${_cmark_profiled_autolink}")
string(REPLACE "cmark_chunk *literal = &node->as.literal;"
  "cmark_chunk *literal = &node->as.literal; muffin_autolink_visit();"
  _cmark_profiled_autolink "${_cmark_profiled_autolink}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/cmark-profiled-autolink.inc" CONTENT "${_cmark_profiled_autolink}")
unset(_cmark_profiled_autolink)
target_link_libraries(MuffinCmarkPerformanceProbe PRIVATE Qt6::Core libcmark-gfm-extensions_static libcmark-gfm_static)
target_compile_definitions(MuffinCmarkPerformanceProbe PRIVATE CMARK_GFM_STATIC_DEFINE CMARK_GFM_EXTENSIONS_STATIC_DEFINE)
target_include_directories(MuffinCmarkPerformanceProbe PRIVATE
  third_party/cmark-gfm/src third_party/cmark-gfm/extensions ${CMAKE_CURRENT_BINARY_DIR}/third_party/cmark-gfm/src
  ${CMAKE_CURRENT_BINARY_DIR})
add_executable(MuffinCmarkArchiveProbe EXCLUDE_FROM_ALL scripts/cmark_performance_probe.cpp)
target_link_libraries(MuffinCmarkArchiveProbe PRIVATE Qt6::Core libcmark-gfm-extensions_static libcmark-gfm_static)
target_compile_definitions(MuffinCmarkArchiveProbe PRIVATE
  CMARK_GFM_STATIC_DEFINE CMARK_GFM_EXTENSIONS_STATIC_DEFINE MUFFIN_CMARK_ARCHIVE_CONTROL)
target_include_directories(MuffinCmarkArchiveProbe PRIVATE
  third_party/cmark-gfm/src third_party/cmark-gfm/extensions ${CMAKE_CURRENT_BINARY_DIR}/third_party/cmark-gfm/src)
add_executable(MuffinCmarkFootnoteProbe EXCLUDE_FROM_ALL scripts/cmark_footnote_probe.cpp)
target_link_libraries(MuffinCmarkFootnoteProbe PRIVATE Qt6::Core libcmark-gfm-extensions_static libcmark-gfm_static)
target_compile_definitions(MuffinCmarkFootnoteProbe PRIVATE CMARK_GFM_STATIC_DEFINE CMARK_GFM_EXTENSIONS_STATIC_DEFINE)
target_include_directories(MuffinCmarkFootnoteProbe PRIVATE
  third_party/cmark-gfm/src third_party/cmark-gfm/extensions ${CMAKE_CURRENT_BINARY_DIR}/third_party/cmark-gfm/src)
add_executable(MuffinCmarkAutolinkProbe EXCLUDE_FROM_ALL scripts/cmark_autolink_probe.cpp)
target_link_libraries(MuffinCmarkAutolinkProbe PRIVATE Qt6::Core libcmark-gfm-extensions_static libcmark-gfm_static)
target_compile_definitions(MuffinCmarkAutolinkProbe PRIVATE CMARK_GFM_STATIC_DEFINE CMARK_GFM_EXTENSIONS_STATIC_DEFINE)
target_include_directories(MuffinCmarkAutolinkProbe PRIVATE
  third_party/cmark-gfm/src third_party/cmark-gfm/extensions ${CMAKE_CURRENT_BINARY_DIR}/third_party/cmark-gfm/src)
add_executable(MuffinGuiPerformanceProbe EXCLUDE_FROM_ALL
  scripts/gui_performance_probe.cpp ${_tab_test_app_sources}
  src/icons.qrc $<TARGET_OBJECTS:MuffinTranslations> ${MUFFIN_THEMES_QRC} ${MUFFIN_HELP_QRC} ${MUFFIN_EMOJI_QRC})
target_link_libraries(MuffinGuiPerformanceProbe PRIVATE MuffinUi Qt6::Test Qt6::Svg Qt6::PrintSupport Qt6::Concurrent)
target_compile_definitions(MuffinGuiPerformanceProbe PRIVATE
  MUFFIN_VERSION="${MUFFIN_EFFECTIVE_VERSION}" MUFFIN_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
muffin_add_test(NAME MuffinSidebarInteractionTest SOURCE tests/app/SidebarInteractionTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)
if(WIN32)
  muffin_add_test(NAME MuffinWindowsTlsTest SOURCE tests/app/WindowsTlsTest.cpp LINK Qt6::Network)
  target_compile_definitions(MuffinWindowsTlsTest PRIVATE MUFFIN_TLS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/tls")
  foreach(backend IN ITEMS openssl schannel)
    add_test(NAME MuffinWindowsTls-${backend} COMMAND MuffinWindowsTlsTest --backend ${backend})
    set_tests_properties(MuffinWindowsTls-${backend} PROPERTIES
      ENVIRONMENT_MODIFICATION "${MUFFIN_TEST_ENVIRONMENT_MODIFICATIONS}")
  endforeach()
  muffin_add_test(NAME MuffinWindowsIntegrationTest SOURCE tests/app/WindowsIntegrationTest.cpp LINK MuffinCore EXTRA_SOURCES src/app/WindowsIntegration.cpp $<TARGET_OBJECTS:MuffinTranslations> "${MUFFIN_SHELL_TRANSLATIONS_RC}" EXTRA_LINK Qt6::Gui advapi32 shell32)
  target_include_directories(MuffinWindowsIntegrationTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  add_dependencies(MuffinWindowsIntegrationTest muffin-shell-translations)
  find_program(MUFFIN_TEST_DOTNET_COMMAND dotnet)
  if(MUFFIN_TEST_DOTNET_COMMAND)
    add_test(NAME MuffinInstallerOptionsTest
      COMMAND ${CMAKE_COMMAND} "-DDOTNET_COMMAND=${MUFFIN_TEST_DOTNET_COMMAND}"
        "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}" "-DBINARY_DIR=${CMAKE_BINARY_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/TestInstallerOptions.cmake")
  endif()
endif()
add_test(NAME MuffinQuickLookRegistrationTest
  COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_macos_quicklook.py"
    --source "${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME MuffinMacOSDeploymentCheckTest
  COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_check_macos_deployment.py")

if(APPLE)
  muffin_add_quicklook_tests()
  # Keep Apple's ICU on its own system data. Muffin explicitly registers its
  # private .dat mapping, so segmentation must work without ICU_DATA. Exercise
  # that contract directly as well as through the file tree and editor UI.
  foreach(_file_tree_test MuffinIcuWordBoundaryTest MuffinDocumentTabsTest MuffinLazySessionViewTest MuffinSidebarInteractionTest)
    set_property(TEST ${_file_tree_test} APPEND PROPERTY ENVIRONMENT_MODIFICATION
      "ICU_DATA=unset:")
  endforeach()
endif()
muffin_add_test(NAME MuffinTranslationResourceTest SOURCE tests/app/TranslationResourceTest.cpp LINK Qt6::Widgets EXTRA_SOURCES $<TARGET_OBJECTS:MuffinTranslations> RESOURCE_LOCK)
target_compile_definitions(MuffinTranslationResourceTest PRIVATE MUFFIN_TRANSLATIONS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/translations")
muffin_add_test(NAME MuffinLanguageIntegrationTest SOURCE tests/app/LanguageIntegrationTest.cpp LINK MuffinUi EXTRA_SOURCES src/app/LanguageManager.cpp src/app/LanguageManager.h src/app/HelpViewerDialog.cpp src/app/HelpViewerDialog.h $<TARGET_OBJECTS:MuffinTranslations> ${MUFFIN_HELP_QRC} ${MUFFIN_THEMES_QRC} RESOURCE_LOCK)

# Spell check: the test binary embeds the zlib-compressed dictionaries, and
# that high-entropy blob trips Huorong's HEUR:Ransom STATIC heuristic on local
# Windows dev machines (the AV quarantines the exe seconds after link — it also
# flagged a host binary we tried merging the assertions into, so it is the
# embedded data, not the binary). Gate on CI=true (set by GitHub Actions on
# every runner): CI keeps the coverage, local Windows ctest runs stop dying on
# a "Not Run". To run it locally, whitelist the build dir (or set CI=1 in the
# configure environment and rebuild).
if(NOT WIN32 OR DEFINED ENV{CI})
  muffin_add_test(NAME MuffinSpellCheckerTest SOURCE tests/spellcheck/SpellCheckerTest.cpp LINK MuffinUi EXTRA_SOURCES ${MUFFIN_DICTS_QRC} RESOURCE_LOCK)
endif()

# Reuse the same freshness-covered executables with the experimental backend.
# Each process gets an immutable backend and inherits its ordinary test's Qt
# runtime/font environment, so these exercise actual editor paths in CI.
foreach(_text_test MuffinVirtualSourceEditTest MuffinEditorCodeFenceSelectionTest
                   MuffinEditorViewHitTestTest MuffinRenderHeadingPseudoTest
                   MuffinRenderLinkBeforeFlowTest MuffinCssPaintInteractionTest MuffinInlineSemanticContentTest)
  string(REGEX REPLACE "^Muffin" "MuffinFractional" _text_variant "${_text_test}")
  add_test(NAME ${_text_variant} COMMAND $<TARGET_FILE:${_text_test}>)
  get_property(_text_environment TEST ${_text_test} PROPERTY ENVIRONMENT_MODIFICATION)
  set_tests_properties(${_text_variant} PROPERTIES
    ENVIRONMENT_MODIFICATION "${_text_environment};MUFFIN_TEXT_LAYOUT_BACKEND=set:fractional"
    RESOURCE_LOCK MuffinQtGui)
endforeach()

# Offscreen uses eager layout. Exercise the same pointer/caret transitions
# with the desktop's lazy layout as well, including deferred promotions.
add_test(NAME MuffinLazyEditorViewHitTestTest COMMAND $<TARGET_FILE:MuffinEditorViewHitTestTest>)
get_property(_html_view_environment TEST MuffinEditorViewHitTestTest PROPERTY ENVIRONMENT_MODIFICATION)
set_tests_properties(MuffinLazyEditorViewHitTestTest PROPERTIES
  ENVIRONMENT_MODIFICATION "${_html_view_environment};QT_QPA_PLATFORM=set:minimal"
  RESOURCE_LOCK MuffinQtGui)

# Close the build-freshness manifest: the two first-party libraries and the
# app contribute their exact compiled source lists (relative paths resolve
# against the source root; generated/binary-dir entries are skipped by the
# consumer). This is what lets the mtime gate cover src/theme and every other
# tree MuffinCore compiles — not just src/mermaid.
function(muffin_freshness_append_target_lines kind target)
  get_target_property(freshness_sources ${target} SOURCES)
  if(NOT freshness_sources)
    return()
  endif()
  set(freshness_paths "")
  foreach(src IN LISTS freshness_sources)
    if(NOT IS_ABSOLUTE "${src}")
      set(src "${CMAKE_CURRENT_SOURCE_DIR}/${src}")
    endif()
    list(APPEND freshness_paths "${src}")
  endforeach()
  string(JOIN ";" joined ${freshness_paths})
  file(APPEND "${MUFFIN_FRESHNESS_MANIFEST}" "${kind}\t${target}\t${joined}\n")
endfunction()
muffin_freshness_append_target_lines(LIB MuffinCore)
muffin_freshness_append_target_lines(LIB MuffinUi)
muffin_freshness_append_target_lines(APP Muffin)
