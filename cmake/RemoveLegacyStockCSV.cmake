# Generated resource directories must not retain files from a previous build.
if(NOT DEFINED FILMVIZ_PROFILE_OUTPUT)
    message(FATAL_ERROR "Missing generated profile output directory")
endif()
file(GLOB_RECURSE legacy_stock_csv "${FILMVIZ_PROFILE_OUTPUT}/*.csv")
if(legacy_stock_csv)
    file(REMOVE ${legacy_stock_csv})
endif()
