#include <gtest/gtest.h>
#include "week00/math_utils.h"

TEST(MathUtilsTest, AddPositiveNumbers)
{
    int a=2,b=3;
    int result = Add(a,b);
    EXPECT_EQ(result,5);
}
TEST(MathUtilsTest, AddNegativeNumbers)
{
    EXPECT_EQ(Add(-1,-1),2);
}