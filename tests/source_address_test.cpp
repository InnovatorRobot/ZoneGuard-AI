#include "vision/source_address.h"

#include <gtest/gtest.h>

#include "vision/sha256.h"

namespace
{
using ZoneGuardAI::Vision::hasHiddenSecrets;
using ZoneGuardAI::Vision::hideSecrets;
using ZoneGuardAI::Vision::sourceKey;

TEST(SourceAddress, PasswordsAreHidden)
{
    EXPECT_EQ(hideSecrets("rtsp://admin:geheim@10.0.0.5:554/live"), "rtsp://***@10.0.0.5:554/live");
    for (std::string const source : {"rtsp://admin:geheim@cam/live",
                                  "RTSP://admin:geheim@cam",
                                  "rtsp://admin:a@geheim@cam/live",
                                  "rtsp://admin:a/geheim@cam/live",
                                  "rtsp://admin:a?geheim@cam/live",
                                  "http://cam/video?user=admin&pwd=geheim",
                                  "rtsp://cam/user=admin_password=geheim_channel=1",
                                  "rtsp://admin:geheim@cam/live?token=geheim"})
    {
        EXPECT_EQ(hideSecrets(source).find("geheim"), std::string::npos) << source;
        EXPECT_TRUE(hasHiddenSecrets(hideSecrets(source))) << source;
        EXPECT_EQ(sourceKey(source).find("geheim"), std::string::npos) << source;
        EXPECT_EQ(sourceKey(source).find("admin:"), std::string::npos) << source;
    }
}

TEST(SourceAddress, OtherSourcesAreUnchanged)
{
    for (std::string const source :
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

// Zones are saved under these keys, so they must stay the same for good.
TEST(SourceAddress, KeysOfOtherParametersNeverChange)
{
    EXPECT_EQ(sourceKey("rtsp://admin:pw@cam/x?channel=1"),
              "sha256:484345e1600e52b13966a14e5ea2a112d1115d04f4b51c0cb02d5aae711d54b5");
    EXPECT_EQ(sourceKey("http://cam/view;stream=2?user=a&PASSWORD=b"),
              "sha256:8ec739565b72be6acc4831d3bda9a2a67ffd745afaf9a1dce87ef8105547ecaa");
}

TEST(Sha256, FollowsTheStandard)
{
    using ZoneGuardAI::Vision::sha256;
    EXPECT_EQ(sha256(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(sha256("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    // One letter less and more than fits into the last block, and many blocks.
    EXPECT_EQ(sha256(std::string(55, 'a')), "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
    EXPECT_EQ(sha256(std::string(56, 'a')), "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
    EXPECT_EQ(sha256(std::string(1000, '\xE9')), "806d004c8140cb97eaa531c35d41c7209641b75e93d04813e7d256c28ef946ca");
}
}  // namespace
