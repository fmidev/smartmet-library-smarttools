#define BOOST_TEST_MODULE "SmartToolScriptTest"

#include "NFmiSmartToolUtil.h"
#include "NFmiSmartToolInterpreter.h"
#include <boost/test/included/unit_test.hpp>
#include <newbase/NFmiFastQueryInfo.h>
#include <newbase/NFmiGlobals.h>
#include <newbase/NFmiParameterName.h>
#include <newbase/NFmiQueryData.h>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>

// Runs smarttool scripts on a small grid (30x70 points, 73 hourly times) with Temperature and
// DewPoint and checks the resulting values against the original data.

namespace
{
const char* datafile = "/usr/share/smartmet/test/data/qdtools/input/griddata.sqd.xz";

std::unique_ptr<NFmiQueryData> original()
{
  return std::make_unique<NFmiQueryData>(datafile, false);
}

std::unique_ptr<NFmiQueryData> run(const std::string& script)
{
  return std::unique_ptr<NFmiQueryData>(
      NFmiSmartToolUtil::ModifyData(script, new NFmiQueryData(datafile, false), false, false));
}

// Apply a check to every grid point and time of the given parameter

template <typename Check>
void compare(NFmiQueryData& theOriginal,
             NFmiQueryData& theResult,
             FmiParameterName theParam,
             Check check)
{
  NFmiFastQueryInfo q1(&theOriginal);
  NFmiFastQueryInfo q2(&theResult);
  BOOST_REQUIRE(q1.Param(theParam));
  BOOST_REQUIRE(q2.Param(theParam));
  BOOST_REQUIRE_EQUAL(q1.SizeLocations(), q2.SizeLocations());
  BOOST_REQUIRE_EQUAL(q1.SizeTimes(), q2.SizeTimes());

  std::size_t n = 0;
  for (q1.ResetTime(), q2.ResetTime(); q1.NextTime() && q2.NextTime();)
    for (q1.ResetLocation(), q2.ResetLocation(); q1.NextLocation() && q2.NextLocation();)
    {
      check(q1.FloatValue(), q2.FloatValue());
      ++n;
    }
  BOOST_CHECK_EQUAL(n, 30U * 70U * 73U);
}

bool close(float a, float b)
{
  return std::abs(a - b) < 1e-3;
}

}  // namespace

BOOST_AUTO_TEST_CASE(addition)
{
  auto orig = original();
  auto result = run("T = T + 1");
  BOOST_REQUIRE(result);
  int bad = 0;
  compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
    if (a == kFloatMissing ? b != kFloatMissing : !close(b, a + 1))
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);
}

BOOST_AUTO_TEST_CASE(other_parameters_are_unchanged)
{
  auto orig = original();
  auto result = run("T = T + 1");
  BOOST_REQUIRE(result);
  int bad = 0;
  compare(*orig, *result, kFmiDewPoint, [&](float a, float b) {
    if (a != b)
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);
}

BOOST_AUTO_TEST_CASE(constant_and_other_parameter)
{
  auto orig = original();
  auto result = run("T = 5\nTD = T - 10");
  BOOST_REQUIRE(result);
  int bad = 0;
  compare(*orig, *result, kFmiTemperature, [&](float, float b) {
    if (!close(b, 5))
      ++bad;
  });
  // The second line sees the value assigned on the first line
  compare(*orig, *result, kFmiDewPoint, [&](float, float b) {
    if (!close(b, -5))
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);
}

BOOST_AUTO_TEST_CASE(if_else)
{
  auto orig = original();
  auto result = run("IF(T > 0)\n{\nT = 1\n}\nELSE\n{\nT = -1\n}");
  BOOST_REQUIRE(result);
  int bad = 0;
  int positive = 0;
  compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
    if (a == kFloatMissing)
      return;
    const float expected = (a > 0 ? 1 : -1);
    if (b != expected)
      ++bad;
    if (b > 0)
      ++positive;
  });
  BOOST_CHECK_EQUAL(bad, 0);
  // The data has both positive and negative temperatures
  BOOST_CHECK_GT(positive, 0);
  BOOST_CHECK_LT(positive, 30 * 70 * 73);
}

BOOST_AUTO_TEST_CASE(variables)
{
  auto orig = original();
  auto result = run("var x = 2\nT = T * x");
  BOOST_REQUIRE(result);
  int bad = 0;
  compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
    if (a == kFloatMissing ? b != kFloatMissing : !close(b, 2 * a))
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);
}

BOOST_AUTO_TEST_CASE(math_function)
{
  auto orig = original();
  auto result = run("T = abs(T)");
  BOOST_REQUIRE(result);
  int bad = 0;
  compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
    if (a == kFloatMissing)
      return;
    if (!close(b, std::abs(a)))
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);
}

BOOST_AUTO_TEST_CASE(syntax_error)
{
  // Errors are reported to stderr and by returning no data
  BOOST_CHECK(!run("T = = 1"));
  BOOST_CHECK(!run("NOSUCHPARAM = 1"));
  BOOST_CHECK(!run("IF(T > 0)\nT = 1\nELSE\nT = -1\nENDIF"));
}

BOOST_AUTO_TEST_CASE(long_tokens)
{
  // A token may be longer than any fixed size buffer
  BOOST_CHECK(!run("T = " + std::string(300, 'a')));

  auto orig = original();
  auto result = run("T = 1." + std::string(300, '0') + "5");
  BOOST_REQUIRE(result);
  int bad = 0;
  compare(*orig, *result, kFmiTemperature, [&](float, float b) {
    if (!close(b, 1))
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);
}

BOOST_AUTO_TEST_CASE(old_style_function_without_closing_parenthesis)
{
  BOOST_CHECK(!run("T = MAX(T 1 2"));
  BOOST_CHECK(!run("T = MAX(T 1 2 3 4"));
  BOOST_CHECK(!run("T = peekxy(T 1 1"));
  BOOST_CHECK(!run("T = RU(T 0 5"));
}

BOOST_AUTO_TEST_CASE(modulo_by_a_fraction)
{
  // The modulo is calculated with integers: a divisor between -1 and 1 is zero and gives a
  // missing value just like the divisor 0. A missing result leaves the data unchanged.
  auto orig = original();
  for (const char* script : {"T = T % 0", "T = T % 0.5", "IF(T % 0.5 > -1000)\n{\nT = 1\n}"})
  {
    auto result = run(script);
    BOOST_REQUIRE(result);
    int bad = 0;
    compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
      if (a != b)
        ++bad;
    });
    BOOST_CHECK_EQUAL(bad, 0);
  }
}

BOOST_AUTO_TEST_CASE(modulo_outside_the_int_range)
{
  // A value outside the int range used to be cast to INT_MIN, and INT_MIN % -1 raised SIGFPE
  auto orig = original();
  auto result = run("T = (T - 3000000000) % -1");
  BOOST_REQUIRE(result);
  int bad = 0;
  compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
    if (a != kFloatMissing && b != 0)
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);
}

BOOST_AUTO_TEST_CASE(vertical_function_help_texts)
{
  // The syntax shown for a function must name the function itself
  NFmiSmartToolInterpreter interpreter(nullptr);
  for (const auto& item : NFmiSmartToolInterpreter::GetTokenVertFunctions())
  {
    const std::string& help = item.second.get<3>();
    BOOST_CHECK_MESSAGE(help.compare(0, item.first.size() + 1, item.first + "(") == 0,
                        item.first << ": " << help);
  }
}

BOOST_AUTO_TEST_CASE(error_inside_if_block)
{
  // An error found while calculating is reported also inside a conditional block
  BOOST_CHECK(!run("T = (T + 1"));
  BOOST_CHECK(!run("IF(T > -1000)\n{\nT = (T + 1\n}"));
  BOOST_CHECK(!run("IF(T > 1000)\n{\nT = 1\n}\nELSE\n{\nT = (T + 1\n}"));
  BOOST_CHECK(!run("IF(T > (5)\n{\nT = 1\n}"));
}

BOOST_AUTO_TEST_CASE(comparison_after_closing_parenthesis)
{
  // A comparison or logical operator may follow a closing parenthesis without a space
  const char* scripts[][2] = {{"IF(abs(T)>5)", "IF(abs(T) > 5)"},
                              {"IF((T)>=5)", "IF((T) >= 5)"},
                              {"IF((T+1)==(T+1))", "IF((T+1) == (T+1))"},
                              {"IF((T)<>5)", "IF((T) <> 5)"},
                              {"IF((T>0)&&(TD>-5))", "IF((T>0) && (TD>-5))"},
                              {"IF((T>5)||(TD>0))", "IF((T>5) || (TD>0))"}};
  auto orig = original();
  for (const auto& script : scripts)
  {
    const std::string block = "\n{\nT = 100\n}";
    auto result = run(script[0] + block);
    auto expected = run(script[1] + block);
    BOOST_REQUIRE(expected);
    BOOST_CHECK_MESSAGE(result, script[0]);
    if (!result)
      continue;
    int bad = 0;
    int changed = 0;
    compare(*expected, *result, kFmiTemperature, [&](float a, float b) {
      if (a != b)
        ++bad;
    });
    compare(*orig, *expected, kFmiTemperature, [&](float a, float b) {
      if (a != b)
        ++changed;
    });
    BOOST_CHECK_MESSAGE(bad == 0, script[0]);
    BOOST_CHECK_MESSAGE(changed > 0, script[1]);
  }
}

BOOST_AUTO_TEST_CASE(unary_plus_in_old_style_function_arguments)
{
  // +1 is the number 1
  const char* scripts[][2] = {{"T = peekxy(T +1 0)", "T = peekxy(T 1 0)"},
                              {"T = peekxy(T -1 +1)", "T = peekxy(T -1 1)"},
                              {"T = MAX(T -1 +1)", "T = MAX(T -1 1)"}};
  auto orig = original();
  for (const auto& script : scripts)
  {
    auto result = run(script[0]);
    auto expected = run(script[1]);
    BOOST_REQUIRE(expected);
    BOOST_REQUIRE(result);
    int bad = 0;
    int changed = 0;
    compare(*expected, *result, kFmiTemperature, [&](float a, float b) {
      if (a != b)
        ++bad;
    });
    compare(*orig, *expected, kFmiTemperature, [&](float a, float b) {
      if (a != b)
        ++changed;
    });
    BOOST_CHECK_MESSAGE(bad == 0, script[0] << ": " << bad << " values differ");
    BOOST_CHECK_MESSAGE(changed > 0, script[1]);
  }
}

BOOST_AUTO_TEST_CASE(integration_function_with_missing_limit_or_empty_range)
{
  // The result is missing, which leaves the data unchanged, instead of a parenthesis error
  auto orig = original();
  for (const char* script : {"T = maxt(MISS, 0, T)",
                             "T = sumt(-1, MISS, T + 1)",
                             "T = maxt(1, -1, abs(T))"})
  {
    auto result = run(script);
    BOOST_CHECK_MESSAGE(result, script);
    if (!result)
      continue;
    int bad = 0;
    compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
      if (a != b)
        ++bad;
    });
    BOOST_CHECK_MESSAGE(bad == 0, script);
  }

  // The normal case
  auto result = run("T = maxt(-1, 1, T)");
  BOOST_REQUIRE(result);
  int changed = 0;
  int bad = 0;
  compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
    if (a != b)
      ++changed;
    if (a != kFloatMissing && b < a)
      ++bad;
  });
  BOOST_CHECK_GT(changed, 0);
  BOOST_CHECK_EQUAL(bad, 0);

  // Errors in the argument list are still errors
  BOOST_CHECK(!run("T = maxt(MISS, 0, T, 5)"));
  BOOST_CHECK(!run("T = maxt(-1, 1, T, 5)"));
  BOOST_CHECK(!run("T = maxt(MISS, 0, (T)"));
}

BOOST_AUTO_TEST_CASE(condition_needs_a_comparison)
{
  // A condition without any comparison used to be true everywhere
  BOOST_CHECK(!run("IF(T + 1)\n{\nT = 0\n}"));
  BOOST_CHECK(!run("IF((T))\n{\nT = 0\n}"));
  BOOST_CHECK(!run("IF(T > 1000)\n{\nT = 0\n}\nELSEIF(T - 1000)\n{\nT = 1\n}"));

  // A calculation may be compared as before
  auto orig = original();
  auto result = run("IF((T + 1) > 1)\n{\nT = 100\n}");
  BOOST_REQUIRE(result);
  int bad = 0;
  compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
    if (a != kFloatMissing && b != (a > 0 ? 100 : a))
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);
}

BOOST_AUTO_TEST_CASE(malformed_number)
{
  // 1.2.3 used to be read silently as 1.2
  BOOST_CHECK(!run("T = 1.2.3"));
  BOOST_CHECK(!run("T = 1..2"));

  auto orig = original();
  auto result = run("T = 1.");
  BOOST_REQUIRE(result);
  int bad = 0;
  compare(*orig, *result, kFmiTemperature, [&](float, float b) {
    if (b != 1)
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);
}

BOOST_AUTO_TEST_CASE(variable_with_extra_underscore_parts)
{
  // Only the parameter, level and producer parts were looked at: T_ec_850_xyz was read as T_ec_850
  NFmiSmartToolInterpreter interpreter(nullptr);
  BOOST_CHECK_NO_THROW(interpreter.Interpret("T = T_ec_850"));
  BOOST_CHECK_THROW(interpreter.Interpret("T = T_ec_850_xyz"), std::exception);
  BOOST_CHECK_THROW(interpreter.Interpret("T = T_ec_850_ec"), std::exception);
}

BOOST_AUTO_TEST_CASE(missing_to_the_power_of_zero)
{
  // MISS ^ 0 used to be 1 because the zero exponent was tested before the missing value
  auto orig = original();
  auto result = run("T = MISS ^ 0\nIF((MISS ^ 0) < 2)\n{\nTD = 100\n}");
  BOOST_REQUIRE(result);
  int bad = 0;
  compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
    if (a != b)
      ++bad;
  });
  compare(*orig, *result, kFmiDewPoint, [&](float a, float b) {
    if (a != b)
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);

  // Anything else to the power of zero is still 1
  result = run("T = T ^ 0");
  BOOST_REQUIRE(result);
  compare(*orig, *result, kFmiTemperature, [&](float a, float b) {
    if (a != kFloatMissing && b != 1)
      ++bad;
  });
  BOOST_CHECK_EQUAL(bad, 0);
}
