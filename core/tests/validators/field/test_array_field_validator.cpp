#include "models/AddressValidator.hpp"
#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>
#include <boxpp/validators/field/array_field_validator.hpp>
#include <boxpp/validators/field/bool_field_validator.hpp>
#include <boxpp/validators/field/double_field_validator.hpp>
#include <boxpp/validators/field/integer_field_validator.hpp>
#include <boxpp/validators/field/string_validator.hpp>
#include <boxpp/validators/object/object_validator_base.hpp>

using json = nlohmann::json;

TEST(ArrayFieldValidatorTest, ValidArrayPasses) {
  json data;
  data["tags"] = json{"one", "two"};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0,
                                                                   10);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, ValidArrayWithDifferentSizeStillPasses) {
  json data;
  data["tags"] = json{"one"};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0,
                                                                   10);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, MissingFieldFails) {
  json data; // no "tags" field

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0,
                                                                   10);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NonArrayFieldFails) {
  json data;
  data["tags"] = "not-an-array";

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0,
                                                                   10);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NullAllowedWhenNullable) {
  json data;
  data["tags"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator(
      "tags", 0, 10, false, true);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NullRejectedWhenNotNullable) {
  json data;
  data["tags"] = nullptr;

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0,
                                                                   10);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, TooShortFails) {
  json data;
  data["tags"] = json{}; // length 0

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 1,
                                                                   10);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, TooLongFails) {
  json data;
  data["tags"] = json{"one", "two", "three"};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::AnyElementValidator> validator("tags", 0,
                                                                   2);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, StringElementWrongTypeFails) {
  json data;
  data["tags"] = json{"one", 2, "three"};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::StringFieldValidator> validator("tags", 0,
                                                                    10);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, StringElementTypesAllValidPass) {
  json data;
  data["tags"] = json{"one", "two", "three"};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::StringFieldValidator> validator("tags", 0,
                                                                    10);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, BoolElementTypesAllValidPass) {
  json data;
  data["flags"] = json{true, false, true};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::BoolFieldValidator> validator("flags", 0,
                                                                  10);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, BoolElementWrongTypeFails) {
  json data;
  data["flags"] = json{true, "not-bool", false};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::BoolFieldValidator> validator("flags", 0,
                                                                  10);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, IntegerElementTypesAllValidPass) {
  json data;
  data["numbers"] = json{1, 2, 3};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::IntegerFieldValidator<int64_t>> validator(
      "numbers", 0, 10);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, IntegerElementWrongTypeFails) {
  json data;
  data["numbers"] = json{1, "two", 3};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::IntegerFieldValidator<int64_t>> validator(
      "numbers", 0, 10);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NumberElementTypesAllValidPass) {
  json data;
  data["values"] = json{1.0, 2.5, 3};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::DoubleFieldValidator<double>> validator(
      "values", 0, 10);

  auto error = validator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NumberElementWrongTypeFails) {
  json data;
  data["values"] = json{1.0, "NaN", 3.5};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::DoubleFieldValidator<double>> validator(
      "values", 0, 10);

  auto error = validator.validate(reader);
  EXPECT_TRUE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NestedObjectElementsAllValidPass) {
  json data;
  data["addresses"] = json::array({json{{"street", "123 Main St"},
                                        {"city", "Springfield"},
                                        {"zipcode", "12345"}},
                                   json{{"street", "456 Oak St"},
                                        {"city", "Metropolis"},
                                        {"zipcode", "54321"}}});

  boxpp::NlohmannJsonReader reader(data);

  // Validate that "addresses" is an array of Address objects in one shot.
  boxpp::ArrayFieldValidator<AddressValidator> arrayValidator("addresses", 1,
                                                              10);
  auto arrayError = arrayValidator.validate(reader);
  EXPECT_FALSE(arrayError.has_value());
}

TEST(ArrayFieldValidatorTest, NestedObjectElementWithErrorFails) {
  json data;
  data["addresses"] =
      json::array({json{{"street", "123 Main St"},
                        {"city", "Springfield"},
                        {"zipcode", "12345"}},
                   // Second element is missing required field "city".
                   json{{"street", "456 Oak St"}, {"zipcode", "54321"}}});

  boxpp::NlohmannJsonReader reader(data);

  // Entire array should fail because one element is not a valid Address.
  boxpp::ArrayFieldValidator<AddressValidator> arrayValidator("addresses", 1,
                                                              10);
  auto arrayError = arrayValidator.validate(reader);
  EXPECT_TRUE(arrayError.has_value());
}

TEST(ArrayFieldValidatorTest, ErrorMessageIncludesElementIndex) {
  json data;
  data["tags"] = json{"valid", "also-valid", 123, "more-valid"};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::StringFieldValidator> validator("tags", 0,
                                                                    10);

  auto error = validator.validate(reader);
  ASSERT_TRUE(error.has_value());

  // Error should mention element index 2 (the first invalid one)
  EXPECT_NE(error->find("Element 2"), std::string::npos);
  EXPECT_NE(error->find("tags"), std::string::npos);
}

TEST(ArrayFieldValidatorTest, StopsAtFirstError) {
  json data;
  // Multiple invalid elements: index 1 and index 3
  data["numbers"] = json{42, "invalid", 100, "also-invalid"};

  boxpp::NlohmannJsonReader reader(data);
  boxpp::ArrayFieldValidator<boxpp::IntegerFieldValidator<int64_t>> validator(
      "numbers", 0, 10);

  auto error = validator.validate(reader);
  ASSERT_TRUE(error.has_value());

  // Should report element 1 (first error), not element 3
  EXPECT_NE(error->find("Element 1"), std::string::npos);
  EXPECT_EQ(error->find("Element 3"), std::string::npos);
}

TEST(ArrayFieldValidatorTest, NestedObjectsWithArraysOfObjects) {
  // Create a complex nested structure:
  // Root object with "companies" array
  // Each company has "locations" array of Address objects
  // Each Address has "street", "city", "zipcode"
  json data;
  data["companies"] = json::array({
      json{
          {"name", "TechCorp"},
          {"locations", json::array({
                            json{{"street", "100 Tech Blvd"},
                                 {"city", "San Francisco"},
                                 {"zipcode", "94105"}},
                            json{{"street", "200 Innovation Dr"},
                                 {"city", "Austin"},
                                 {"zipcode", "78701"}},
                        })},
      },
      json{
          {"name", "StartupInc"},
          {"locations", json::array({
                            json{{"street", "300 Startup Ave"},
                                 {"city", "New York"},
                                 {"zipcode", "10001"}},
                            json{{"street", "400 Venture St"},
                                 {"city", "Boston"},
                                 {"zipcode", "02101"}},
                            json{{"street", "500 Growth Way"},
                                 {"city", "Seattle"},
                                 {"zipcode", "98101"}},
                        })},
      },
  });

  boxpp::NlohmannJsonReader reader(data);

  // Define a validator for a Company object that has an array of Address
  // objects
  class CompanyValidator : public boxpp::ObjectValidatorBase {
  public:
    CompanyValidator() {
      registerValidator(nameValidator_);
      registerValidator(locationsValidator_);
    }

  private:
    boxpp::StringFieldValidator nameValidator_{"name", std::nullopt, 1, 100};
    boxpp::ArrayFieldValidator<AddressValidator> locationsValidator_{
        "locations", 1, 10};
  };

  // Validate the "companies" array
  boxpp::ArrayFieldValidator<CompanyValidator> companiesValidator("companies",
                                                                  1, 100);
  auto error = companiesValidator.validate(reader);
  EXPECT_FALSE(error.has_value());
}

TEST(ArrayFieldValidatorTest, NestedObjectsWithArraysReportsDeepErrors) {
  // Same structure as above, but with an error in the nested Address
  json data;
  data["companies"] = json::array({
      json{
          {"name", "TechCorp"},
          {"locations", json::array({
                            json{{"street", "100 Tech Blvd"},
                                 {"city", "San Francisco"},
                                 {"zipcode", "94105"}},
                            // This address has invalid zipcode (too short)
                            json{{"street", "200 Innovation Dr"},
                                 {"city", "Austin"},
                                 {"zipcode", "123"}},
                        })},
      },
  });

  boxpp::NlohmannJsonReader reader(data);

  class CompanyValidator : public boxpp::ObjectValidatorBase {
  public:
    CompanyValidator() {
      registerValidator(nameValidator_);
      registerValidator(locationsValidator_);
    }

  private:
    boxpp::StringFieldValidator nameValidator_{"name", std::nullopt, 1, 100};
    boxpp::ArrayFieldValidator<AddressValidator> locationsValidator_{
        "locations", 1, 10};
  };

  boxpp::ArrayFieldValidator<CompanyValidator> companiesValidator("companies",
                                                                  1, 100);
  auto error = companiesValidator.validate(reader);
  ASSERT_TRUE(error.has_value());

  // Error should indicate which element in the companies array failed
  EXPECT_NE(error->find("Element 0"), std::string::npos);
  EXPECT_NE(error->find("companies"), std::string::npos);
}

TEST(ArrayFieldValidatorTest, NestedMultipleLevelsDeep) {
  // Test 3 levels: root array → objects with arrays → objects
  json data;
  data["departments"] = json::array({
      json{
          {"name", "Engineering"},
          {"teams", json::array({
                        json{
                            {"teamName", "Backend"},
                            {"offices", json::array({
                                            json{{"street", "1 Tech Plaza"},
                                                 {"city", "NYC"},
                                                 {"zipcode", "10001"}},
                                        })},
                        },
                        json{
                            {"teamName", "Frontend"},
                            {"offices", json::array({
                                            json{{"street", "2 Tech Plaza"},
                                                 {"city", "NYC"},
                                                 {"zipcode", "10001"}},
                                            json{{"street", "3 Remote St"},
                                                 {"city", "Austin"},
                                                 {"zipcode", "78701"}},
                                        })},
                        },
                    })},
      },
      json{
          {"name", "Sales"},
          {"teams", json::array({
                        json{
                            {"teamName", "Enterprise"},
                            {"offices", json::array({
                                            json{{"street", "100 Sales Ave"},
                                                 {"city", "Chicago"},
                                                 {"zipcode", "60601"}},
                                        })},
                        },
                    })},
      },
  });

  boxpp::NlohmannJsonReader reader(data);

  // Team has teamName and offices (array of addresses)
  class TeamValidator : public boxpp::ObjectValidatorBase {
  public:
    TeamValidator() {
      registerValidator(teamNameValidator_);
      registerValidator(officesValidator_);
    }

  private:
    boxpp::StringFieldValidator teamNameValidator_{"teamName", std::nullopt, 1,
                                                   100};
    boxpp::ArrayFieldValidator<AddressValidator> officesValidator_{"offices", 1,
                                                                   10};
  };

  // Department has name and teams (array of Team objects)
  class DepartmentValidator : public boxpp::ObjectValidatorBase {
  public:
    DepartmentValidator() {
      registerValidator(nameValidator_);
      registerValidator(teamsValidator_);
    }

  private:
    boxpp::StringFieldValidator nameValidator_{"name", std::nullopt, 1, 100};
    boxpp::ArrayFieldValidator<TeamValidator> teamsValidator_{"teams", 1, 20};
  };

  // Validate the departments array
  boxpp::ArrayFieldValidator<DepartmentValidator> departmentsValidator(
      "departments", 1, 50);
  auto error = departmentsValidator.validate(reader);
  EXPECT_FALSE(error.has_value()) << (error ? *error : "");
}
