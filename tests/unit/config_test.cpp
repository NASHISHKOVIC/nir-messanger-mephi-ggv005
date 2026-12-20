#include <gtest/gtest.h>

#include "nir/config.hpp"

TEST(Config, ParsesKeysAndValues) {
    auto config = nir::Config::parse("mode = M2\n  T=100  \n# комментарий\n\nhost = 127.0.0.1 # хвост\n");
    ASSERT_TRUE(config.has_value()) << config.error();
    EXPECT_EQ(config->get("mode"), "M2");
    EXPECT_EQ(config->get("host"), "127.0.0.1");
    EXPECT_EQ(config->get_int("T", 0).value(), 100);
    EXPECT_FALSE(config->has("B"));
}

TEST(Config, Fallbacks) {
    auto config = nir::Config::parse("");
    ASSERT_TRUE(config.has_value());
    EXPECT_EQ(config->get("port", "5000"), "5000");
    EXPECT_EQ(config->get_int("k", 5).value(), 5);
    EXPECT_DOUBLE_EQ(config->get_double("lambda", 2.5).value(), 2.5);
}

TEST(Config, Doubles) {
    auto config = nir::Config::parse("lambda = 0.25\n");
    ASSERT_TRUE(config.has_value());
    EXPECT_DOUBLE_EQ(config->get_double("lambda", 0).value(), 0.25);
}

TEST(Config, BadNumber) {
    auto config = nir::Config::parse("T = 10ms\n");
    ASSERT_TRUE(config.has_value());
    EXPECT_FALSE(config->get_int("T", 0).has_value());
}

TEST(Config, LineWithoutEquals) {
    auto config = nir::Config::parse("mode M0\n");
    ASSERT_FALSE(config.has_value());
    EXPECT_NE(config.error().find("строка 1"), std::string::npos);
}

TEST(Config, EmptyKey) {
    EXPECT_FALSE(nir::Config::parse(" = 5\n").has_value());
}

TEST(Config, LastValueWins) {
    auto config = nir::Config::parse("B = 256\nB = 512\n");
    ASSERT_TRUE(config.has_value());
    EXPECT_EQ(config->get_int("B", 0).value(), 512);
}

TEST(Config, MissingFile) {
    EXPECT_FALSE(nir::Config::load("/nonexistent/nir.conf").has_value());
}
