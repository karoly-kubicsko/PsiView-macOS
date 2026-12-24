# The application for Linux: GTK 4 and libadwaita, OpenGL 3.3.
find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4>=4.14)
pkg_check_modules(ADWAITA REQUIRED IMPORTED_TARGET libadwaita-1>=1.5)
pkg_check_modules(EPOXY REQUIRED IMPORTED_TARGET epoxy)
pkg_check_modules(PANGOCAIRO REQUIRED IMPORTED_TARGET pangocairo)

# ---- the renderer: no GTK in it, so that it can be tested without a display
add_library(psiview_gl STATIC src/gl_renderer.cpp src/text_atlas.cpp src/off_screen.cpp)
target_include_directories(psiview_gl PUBLIC src)
target_link_libraries(psiview_gl PUBLIC psiview_core PkgConfig::EPOXY PkgConfig::PANGOCAIRO)

# ---- the application
file(GLOB PSIVIEW_LINUX_SOURCES CONFIGURE_DEPENDS src/*.cpp)
list(REMOVE_ITEM PSIVIEW_LINUX_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/src/gl_renderer.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/text_atlas.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/off_screen.cpp)
add_executable(psiview ${PSIVIEW_LINUX_SOURCES})
target_link_libraries(psiview PRIVATE psiview_gl PkgConfig::GTK4 PkgConfig::ADWAITA)
target_include_directories(psiview SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
include(GNUInstallDirs)
target_compile_definitions(psiview PRIVATE
  PSIVIEW_VERSION="${PROJECT_VERSION}"
  PSIVIEW_EXAMPLES_SOURCE="${PROJECT_SOURCE_DIR}/examples"
  PSIVIEW_ICONS_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}/data/icons")

# ---- installation: the program, its examples, and what the desktop needs to know about it
install(TARGETS psiview RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY ${PROJECT_SOURCE_DIR}/examples DESTINATION ${CMAKE_INSTALL_DATADIR}/psiview)
install(FILES ${PROJECT_SOURCE_DIR}/third_party/Licences.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/psiview)
install(DIRECTORY data/icons/hicolor DESTINATION ${CMAKE_INSTALL_DATADIR}/icons)
install(FILES data/org.psilab.PsiView.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/org.psilab.PsiView.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES data/org.psilab.PsiView.mime.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages RENAME org.psilab.PsiView.xml)

# ---- packages: `cpack -G DEB` or `cpack -G TGZ` in the build folder
set(CPACK_PACKAGE_NAME psiview)
set(CPACK_PACKAGE_VENDOR "ΨLab")
set(CPACK_PACKAGE_CONTACT "https://github.com/karoly-kubicsko/PsiView-macOS")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Molecules and orbitals in 3D")
set(CPACK_PACKAGE_DESCRIPTION "ΨView shows the results of quantum-chemical calculations: molecules, orbitals, densities, electrostatic potentials, normal modes, optimisations and scans, from ΨLab, Gaussian, ORCA, Psi4 and others.")
set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
set(CPACK_STRIP_FILES ON)
set(CPACK_VERBATIM_VARIABLES ON)
set(CPACK_DEBIAN_PACKAGE_SECTION science)
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/karoly-kubicsko/PsiView-macOS")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_GENERATOR "DEB;TGZ")
include(CPack)

if(PSIVIEW_BUILD_TESTS)
  # the desktop files are checked where the tools for it are installed
  find_program(DESKTOP_FILE_VALIDATE desktop-file-validate)
  find_program(APPSTREAMCLI appstreamcli)
  if(DESKTOP_FILE_VALIDATE)
    add_test(NAME desktop_file COMMAND ${DESKTOP_FILE_VALIDATE} ${CMAKE_CURRENT_SOURCE_DIR}/data/org.psilab.PsiView.desktop)
  endif()
  if(APPSTREAMCLI)
    add_test(NAME metainfo COMMAND ${APPSTREAMCLI} validate --no-net ${CMAKE_CURRENT_SOURCE_DIR}/data/org.psilab.PsiView.metainfo.xml)
  endif()

  # the Metal shaders of the macOS application are translated from these
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_FOUND)
    add_test(NAME metal_shaders COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/macos/tools/translate_shaders.py --check)
  endif()

  add_executable(test_renderer tests/test_renderer.cpp)
  target_include_directories(test_renderer PRIVATE ${PROJECT_SOURCE_DIR}/core/tests)
  target_link_libraries(test_renderer PRIVATE psiview_gl)
  target_compile_definitions(test_renderer PRIVATE PSIVIEW_EXAMPLES="${PROJECT_SOURCE_DIR}/examples")
  add_test(NAME renderer COMMAND test_renderer)
  # 77: this machine has no OpenGL at all
  set_tests_properties(renderer PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
endif()
