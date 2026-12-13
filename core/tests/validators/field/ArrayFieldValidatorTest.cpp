#include "models/AddressValidator.hpp"
#include "nlohmann/json.hpp"

#include <cstdint>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/validators/ObjectValidatorBase.hpp>
#include <boxpp/validators/field/ArrayFieldValidator.hpp>
#include <boxpp/validators/field/BoolFieldValidator.hpp>
#include <boxpp/validators/field/DoubleFieldValidator.hpp>
#include <boxpp/validators/field/IntegerFieldValidator.hpp>
#include <boxpp/validators/field/StringFieldValidator.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

TEST(ArrayFieldValidatorTest, ValidArrayPasses)
{
  const json data = {{"tags", json{"one", "two"}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, ValidArrayWithDifferentSizeStillPasses)
{
  const json data = {{"tags", json{"one"}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, MissingFieldFails)
{
  const json data; // no "tags" field

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NonArrayFieldFails)
{
  const json data = {{"tags", "not-an-array"}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NullAllowedWhenNullable)
{
  const json data = {{"tags", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0, 10, false, true);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NullRejectedWhenNotNullable)
{
  const json data = {{"tags", nullptr}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, TooShortFails)
{
  const json data = {{"tags", json{}}}; // length 0

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 1, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, TooLongFails)
{
  const json data = {{"tags", json{"one", "two", "three"}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0, 2);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, StringElementWrongTypeFails)
{
  const json data = {{"tags", json{"one", 2, "three"}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::StringFieldValidator> validator("tags", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, StringElementTypesAllValidPass)
{
  const json data = {{"tags", json{"one", "two", "three"}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::StringFieldValidator> validator("tags", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, BoolElementTypesAllValidPass)
{
  const json data = {{"flags", json{true, false, true}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::BoolFieldValidator> validator("flags", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, BoolElementWrongTypeFails)
{
  const json data = {{"flags", json{true, "not-bool", false}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::BoolFieldValidator> validator("flags", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, IntegerElementTypesAllValidPass)
{
  const json data = {{"numbers", json{1, 2, 3}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::IntegerFieldValidator<std::int64_t>> validator("numbers", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, IntegerElementWrongTypeFails)
{
  const json data = {{"numbers", json{1, "two", 3}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::IntegerFieldValidator<std::int64_t>> validator("numbers", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NumberElementTypesAllValidPass)
{
  const json data = {{"values", json{1.0, 2.5, 3}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::DoubleFieldValidator<double>> validator("values", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NumberElementWrongTypeFails)
{
  const json data = {{"values", json{1.0, "NaN", 3.5}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::DoubleFieldValidator<double>> validator("values", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NestedObjectElementsAllValidPass)
{
  const json data = {{"addresses",
                      json::array({json{{"street", "123 Main St"}, {"city", "Springfield"}, {"zipcode", "12345"}},
                                   json{{"street", "456 Oak St"}, {"city", "Metropolis"}, {"zipcode", "54321"}}})}};

  const boxpp::NlohmannJsonReader reader(data);

  // Validate that "addresses" is an array of Address objects in one shot.
  const boxpp::ArrayFieldValidator<AddressValidator> arrayValidator("addresses", 1, 10);
  const std::optional<std::string> arrayError = arrayValidator.validate(reader);
  EXPECT_FALSE(arrayError.has_value());
}

TEST(ArrayFieldValidatorTest, NestedObjectElementWithErrorFails)
{
  const json data = {{"addresses",
                      json::array({json{{"street", "123 Main St"}, {"city", "Springfield"}, {"zipcode", "12345"}},
                                   // Second element is missing required field "city".
                                   json{{"street", "456 Oak St"}, {"zipcode", "54321"}}})}};

  const boxpp::NlohmannJsonReader reader(data);

  // Entire array should fail because one element is not a valid Address.
  const boxpp::ArrayFieldValidator<AddressValidator> arrayValidator("addresses", 1, 10);
  const std::optional<std::string> arrayError = arrayValidator.validate(reader);
  EXPECT_TRUE(arrayError.has_value());
}

TEST(ArrayFieldValidatorTest, ErrorMessageIncludesElementIndex)
{
  const json data = {{"tags", json{"valid", "also-valid", 123, "more-valid"}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::StringFieldValidator> validator("tags", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  ASSERT_TRUE(error.has_value());

  // Error should mention element index 2 (the first invalid one)
  EXPECT_NE(error->find("Element 2"), std::string::npos);
  EXPECT_NE(error->find("tags"), std::string::npos);
}

TEST(ArrayFieldValidatorTest, StopsAtFirstError)
{
  // Multiple invalid elements: index 1 and index 3
  const json data = {{"numbers", json{42, "invalid", 100, "also-invalid"}}};

  const boxpp::NlohmannJsonReader reader(data);
  const boxpp::ArrayFieldValidator<boxpp::IntegerFieldValidator<std::int64_t>> validator("numbers", 0, 10);

  const std::optional<std::string> error = validator.validate(reader);
  ASSERT_TRUE(error.has_value());

  // Should report element 1 (first error), not element 3
  EXPECT_NE(error->find("Element 1"), std::string::npos);
  EXPECT_EQ(error->find("Element 3"), std::string::npos);
}

TEST(ArrayFieldValidatorTest, NestedObjectsWithArraysOfObjects)
{
  // Create a complex nested structure:
  // Root object with "companies" array
  // Each company has "locations" array of Address objects
  // Each Address has "street", "city", "zipcode"
  const json data = {{"companies",
                      json::array({
                        json{
                          {"name", "TechCorp"},
                          {"locations",
                           json::array({
                             json{{"street", "100 Tech Blvd"}, {"city", "San Francisco"}, {"zipcode", "94105"}},
                             json{{"street", "200 Innovation Dr"}, {"city", "Austin"}, {"zipcode", "78701"}},
                           })},
                        },
                        json{
                          {"name", "StartupInc"},
                          {"locations",
                           json::array({
                             json{{"street", "300 Startup Ave"}, {"city", "New York"}, {"zipcode", "10001"}},
                             json{{"street", "400 Venture St"}, {"city", "Boston"}, {"zipcode", "02101"}},
                             json{{"street", "500 Growth Way"}, {"city", "Seattle"}, {"zipcode", "98101"}},
                           })},
                        },
                      })}};

  const boxpp::NlohmannJsonReader reader(data);

  // Define a validator for a Company object that has an array of Address
  // objects
  class CompanyValidator : public boxpp::ObjectValidatorBase
  {
  public:
    CompanyValidator()
    {
      registerValidator(nameValidator_);
      registerValidator(locationsValidator_);
    }

  private:
    boxpp::StringFieldValidator nameValidator_{"name", std::nullopt, 1, 100};
    boxpp::ArrayFieldValidator<AddressValidator> locationsValidator_{"locations", 1, 10};
  };

  // Validate the "companies" array
  const boxpp::ArrayFieldValidator<CompanyValidator> companiesValidator("companies", 1, 100);
  const std::optional<std::string> error = companiesValidator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NestedObjectsWithArraysReportsDeepErrors)
{
  // Same structure as above, but with an error in the nested Address
  const json data = {{"companies",
                      json::array({
                        json{
                          {"name", "TechCorp"},
                          {"locations",
                           json::array({
                             json{{"street", "100 Tech Blvd"}, {"city", "San Francisco"}, {"zipcode", "94105"}},
                             // This address has invalid zipcode (too short)
                             json{{"street", "200 Innovation Dr"}, {"city", "Austin"}, {"zipcode", "123"}},
                           })},
                        },
                      })}};

  const boxpp::NlohmannJsonReader reader(data);

  class CompanyValidator : public boxpp::ObjectValidatorBase
  {
  public:
    CompanyValidator()
    {
      registerValidator(nameValidator_);
      registerValidator(locationsValidator_);
    }

  private:
    boxpp::StringFieldValidator nameValidator_{"name", std::nullopt, 1, 100};
    boxpp::ArrayFieldValidator<AddressValidator> locationsValidator_{"locations", 1, 10};
  };

  const boxpp::ArrayFieldValidator<CompanyValidator> companiesValidator("companies", 1, 100);
  const std::optional<std::string> error = companiesValidator.validate(reader);
  ASSERT_TRUE(error.has_value());

  // Error should indicate which element in the companies array failed
  EXPECT_NE(error->find("Element 0"), std::string::npos);
  EXPECT_NE(error->find("companies"), std::string::npos);
}

TEST(ArrayFieldValidatorTest, NestedMultipleLevelsDeep)
{
  // Test 3 levels: root array → objects with arrays → objects
  const json data = {{"departments",
                      json::array({
                        json{
                          {"name", "Engineering"},
                          {"teams",
                           json::array({
                             json{
                               {"teamName", "Backend"},
                               {"offices",
                                json::array({
                                  json{{"street", "1 Tech Plaza"}, {"city", "NYC"}, {"zipcode", "10001"}},
                                })},
                             },
                             json{
                               {"teamName", "Frontend"},
                               {"offices",
                                json::array({
                                  json{{"street", "2 Tech Plaza"}, {"city", "NYC"}, {"zipcode", "10001"}},
                                  json{{"street", "3 Remote St"}, {"city", "Austin"}, {"zipcode", "78701"}},
                                })},
                             },
                           })},
                        },
                        json{
                          {"name", "Sales"},
                          {"teams",
                           json::array({
                             json{
                               {"teamName", "Enterprise"},
                               {"offices",
                                json::array({
                                  json{{"street", "100 Sales Ave"}, {"city", "Chicago"}, {"zipcode", "60601"}},
                                })},
                             },
                           })},
                        },
                      })}};

  const boxpp::NlohmannJsonReader reader(data);

  // Team has teamName and offices (array of addresses)
  class TeamValidator : public boxpp::ObjectValidatorBase
  {
  public:
    TeamValidator()
    {
      registerValidator(teamNameValidator_);
      registerValidator(officesValidator_);
    }

  private:
    boxpp::StringFieldValidator teamNameValidator_{"teamName", std::nullopt, 1, 100};
    boxpp::ArrayFieldValidator<AddressValidator> officesValidator_{"offices", 1, 10};
  };

  // Department has name and teams (array of Team objects)
  class DepartmentValidator : public boxpp::ObjectValidatorBase
  {
  public:
    DepartmentValidator()
    {
      registerValidator(nameValidator_);
      registerValidator(teamsValidator_);
    }

  private:
    boxpp::StringFieldValidator nameValidator_{"name", std::nullopt, 1, 100};
    boxpp::ArrayFieldValidator<TeamValidator> teamsValidator_{"teams", 1, 20};
  };

  // Validate the departments array
  const boxpp::ArrayFieldValidator<DepartmentValidator> departmentsValidator("departments", 1, 50);
  const std::optional<std::string> error = departmentsValidator.validate(reader);
  EXPECT_FALSE(error.has_value()) << (error ? *error : "");
}
