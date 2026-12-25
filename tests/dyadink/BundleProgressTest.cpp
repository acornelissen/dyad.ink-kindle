#include <gtest/gtest.h>

#include <cstdint>

#include "CatalogDownloadProgress.h"

TEST(CatalogDownloadProgress, ThreeFilesShareOneBar) {
  CatalogDownloadProgress progress(3);
  EXPECT_EQ(progress.fileNumber(), 1u);
  EXPECT_EQ(progress.total, 100u);
  EXPECT_EQ(progress.update(100, 100), 33);
  progress.fileStaged();
  EXPECT_EQ(progress.fileNumber(), 2u);
  EXPECT_EQ(progress.update(0, 27600000), 33);
  EXPECT_EQ(progress.update(13800000, 27600000), 50);
  progress.fileStaged();
  EXPECT_EQ(progress.fileNumber(), 3u);
  EXPECT_EQ(progress.update(0, 34400000), 66);
  EXPECT_EQ(progress.update(17200000, 34400000), 83);
  progress.fileStaged();
  EXPECT_EQ(progress.fileNumber(), 3u);
  EXPECT_EQ(progress.value, 100u);
}

TEST(CatalogDownloadProgress, MissingLengthsAdvanceOnlyOnSuccessfulStaging) {
  CatalogDownloadProgress progress(2);
  EXPECT_EQ(progress.update(100, 0), 0);
  progress.fileStaged();
  EXPECT_EQ(progress.value, 50u);
  EXPECT_EQ(progress.update(20000, 0), 50);
  progress.fileStaged();
  EXPECT_EQ(progress.value, 100u);
}

TEST(CatalogDownloadProgress, RestartAndInconsistentLengthsCannotReverseOrOverrunAFile) {
  CatalogDownloadProgress progress(2);
  EXPECT_EQ(progress.update(800, 1000), 40);
  EXPECT_EQ(progress.update(1, 2000), 40);
  EXPECT_EQ(progress.update(200, 0), 40);
  EXPECT_EQ(progress.update(UINT32_MAX, 1), 50);
  progress.fileStaged();
  EXPECT_EQ(progress.update(UINT32_MAX / 2, UINT32_MAX), 74);
  EXPECT_EQ(progress.update(UINT32_MAX, UINT32_MAX), 99);
  progress.fileStaged();
  EXPECT_EQ(progress.value, 100u);
}

TEST(CatalogDownloadProgress, SingleFilesStillReportBytesAndResetOnRetry) {
  CatalogDownloadProgress progress(1);
  EXPECT_EQ(progress.update(75, 150), 50);
  EXPECT_EQ(progress.value, 75u);
  EXPECT_EQ(progress.total, 150u);
  progress.startFile();
  EXPECT_EQ(progress.value, 0u);
  EXPECT_EQ(progress.total, 0u);
  EXPECT_EQ(progress.update(8000, 0), 0);
  EXPECT_EQ(progress.value, 8000u);
  EXPECT_EQ(progress.total, 0u);
}
