#include "base/files/file_path.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "velocity/browser/velocity_download_manager_delegate.h"

namespace velocity {

TEST(DownloadSafety, ExecutableTypesNeedConfirmation) {
  for (const char* name :
       {"install.sh", "Game.AppImage", "app.desktop", "setup.EXE", "pkg.deb",
        "tool.run", "script.py", "lib.so", "x.flatpakref"}) {
    EXPECT_TRUE(IsDangerousDownloadType(base::FilePath(name))) << name;
  }
}

TEST(DownloadSafety, DocumentsAndMediaDoNot) {
  for (const char* name : {"report.pdf", "photo.jpg", "song.mp3", "data.zip",
                           "notes.txt", "noextension", "archive.tar.gz"}) {
    EXPECT_FALSE(IsDangerousDownloadType(base::FilePath(name))) << name;
  }
}

TEST(DownloadSafety, HiddenAndEmptyNamesFixed) {
  EXPECT_EQ("bashrc", SafeDownloadFileName(base::FilePath(".bashrc")).value());
  EXPECT_EQ("download", SafeDownloadFileName(base::FilePath("..")).value());
  EXPECT_EQ("download", SafeDownloadFileName(base::FilePath("")).value());
  EXPECT_EQ("report.pdf",
            SafeDownloadFileName(base::FilePath("report.pdf")).value());
}

TEST(DownloadSafety, NoDirectoryComponents) {
  EXPECT_EQ("passwd",
            SafeDownloadFileName(base::FilePath("../../etc/passwd")).value());
}

}  // namespace velocity
