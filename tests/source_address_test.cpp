#include "vision/source_address.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Vision::hasHiddenSecrets;
using ZoneGuardAI::Vision::hideSecrets;
using ZoneGuardAI::Vision::sourceKey;

TEST(SourceAddress, PasswordsAreHidden)
{
    EXPECT_EQ(hideSecrets("rtsp://admin:geheim@10.0.0.5:554/live"), "rtsp://***@10.0.0.5:554/live");
    for (QString const source : {"rtsp://admin:geheim@cam/live",
                                  "RTSP://admin:geheim@cam",
                                  "rtsp://admin:a@geheim@cam/live",
                                  "rtsp://admin:a/geheim@cam/live",
                                  "rtsp://admin:a?geheim@cam/live",
                                  "http://cam/video?user=admin&pwd=geheim",
                                  "rtsp://cam/user=admin_password=geheim_channel=1",
                                  "rtsp://admin:geheim@cam/live?token=geheim"})
    {
        EXPECT_FALSE(hideSecrets(source).contains("geheim")) << source.toStdString();
        EXPECT_TRUE(hasHiddenSecrets(hideSecrets(source))) << source.toStdString();
        EXPECT_FALSE(sourceKey(source).contains("geheim")) << source.toStdString();
        EXPECT_FALSE(sourceKey(source).contains("admin:")) << source.toStdString();
    }
}

TEST(SourceAddress, OtherSourcesAreUnchanged)
{
    for (QString const source :
         {"0",
          "/dev/video0",
          "/videos/a@b=c?.mp4",
          "C:\\videos\\a.mp4",
          "rtsp://10.0.0.5:554/live"})
    {
        EXPECT_EQ(hideSecrets(source), source);
        EXPECT_FALSE(hasHiddenSecrets(source));
        EXPECT_EQ(sourceKey(source), source);
    }
}

TEST(SourceAddress, KeysIgnoreThePasswordButTellChannelsApart)
{
    EXPECT_EQ(sourceKey("rtsp://admin:old@cam/live"), sourceKey("rtsp://admin:new@cam/live"));
    EXPECT_EQ(sourceKey("rtsp://cam/x?channel=1&password=old"),
              sourceKey("rtsp://cam/x?channel=1&password=new"));
    EXPECT_NE(sourceKey("rtsp://admin:pw@cam/x?channel=1"),
              sourceKey("rtsp://admin:pw@cam/x?channel=2"));
}
}  // namespace
