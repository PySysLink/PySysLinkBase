#include <gtest/gtest.h>

#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>

#include <PySysLinkBase/DynamicLibrary.h>

using namespace PySysLinkBase;

namespace
{
    const std::string libraryPath = std::string(TEST_LIBRARY_DIR) + "/libDynamicLibraryTest" + DynamicLibrary::EXTENSION;

    template <typename Function>
    Function* Find(void* library, const std::string& name)
    {
        return reinterpret_cast<Function*>(DynamicLibrary::FindSymbol(library, name));
    }
}

TEST(DynamicLibrary, FunctionsOfALibrary)
{
    void* library = DynamicLibrary::Open(libraryPath);
    ASSERT_NE(library, nullptr) << DynamicLibrary::GetError();
    const auto getAnswer = Find<int()>(library, "GetAnswer");
    ASSERT_NE(getAnswer, nullptr) << DynamicLibrary::GetError();
    EXPECT_EQ(getAnswer(), 42);
    EXPECT_TRUE(std::filesystem::equivalent(
        std::filesystem::u8path(DynamicLibrary::GetPathOf(reinterpret_cast<const void*>(getAnswer))), std::filesystem::u8path(libraryPath)));

    EXPECT_EQ(DynamicLibrary::FindSymbol(library, "Missing"), nullptr);
    EXPECT_FALSE(DynamicLibrary::GetError().empty());
    DynamicLibrary::Close(library);
}

TEST(DynamicLibrary, LoadedLibraries)
{
    EXPECT_EQ(DynamicLibrary::Open(libraryPath, DynamicLibrary::ONLY_LOADED), nullptr);
    EXPECT_EQ(DynamicLibrary::FindLoadedSymbol("GetAnswer"), nullptr);

    void* library = DynamicLibrary::Open(libraryPath, DynamicLibrary::GLOBAL);
    ASSERT_NE(library, nullptr) << DynamicLibrary::GetError();
    void* sameLibrary = DynamicLibrary::Open(libraryPath, DynamicLibrary::ONLY_LOADED);
    EXPECT_EQ(sameLibrary, library);
    EXPECT_EQ(DynamicLibrary::FindLoadedSymbol("GetAnswer"), DynamicLibrary::FindSymbol(library, "GetAnswer"));
    DynamicLibrary::Close(sameLibrary);
    DynamicLibrary::Close(library);
}

TEST(DynamicLibrary, ExceptionsOfALibrary)
{
    void* library = DynamicLibrary::Open(libraryPath);
    ASSERT_NE(library, nullptr) << DynamicLibrary::GetError();
    const auto throwError = Find<void()>(library, "ThrowError");
    ASSERT_NE(throwError, nullptr);
    try
    {
        throwError();
        ADD_FAILURE() << "There was no exception";
    }
    catch (const std::invalid_argument& error)
    {
        EXPECT_STREQ(error.what(), "error of the library");
    }
    EXPECT_EQ(std::uncaught_exceptions(), 0);
    DynamicLibrary::Close(library);
}

TEST(DynamicLibrary, MissingLibrary)
{
    EXPECT_EQ(DynamicLibrary::Open(std::string(TEST_LIBRARY_DIR) + "/libMissing" + DynamicLibrary::EXTENSION), nullptr);
    EXPECT_FALSE(DynamicLibrary::GetError().empty());
}

TEST(DynamicLibrary, NamesOfTheLibraries)
{
    const std::string extension = DynamicLibrary::EXTENSION;
    EXPECT_TRUE(DynamicLibrary::HasLibraryName("libBlocksA-0.1.0" + extension, "Blocks"));
    EXPECT_FALSE(DynamicLibrary::HasLibraryName("BlocksA" + extension, "Blocks"));
    EXPECT_FALSE(DynamicLibrary::HasLibraryName("libOther" + extension, "Blocks"));
    EXPECT_FALSE(DynamicLibrary::HasLibraryName("libBlocksA" + extension + ".a", "Blocks"));
}
