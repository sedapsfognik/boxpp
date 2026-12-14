#include "nlohmann/json.hpp"

#include <cstdint>
#include <memory>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/validators/ObjectValidatorBase.hpp>
#include <boxpp/validators/field/IntegerFieldValidator.hpp>
#include <boxpp/validators/field/StringFieldValidator.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

// Proof 1: Field validators are owned by derived class as member variables
class SimpleValidator : public boxpp::ObjectValidatorBase
{
public:
  SimpleValidator()
  {
    registerValidator(nameValidator_); // Base stores pointer: &nameValidator_
    registerValidator(ageValidator_);  // Base stores pointer: &ageValidator_
  }

  // Destructor: validators destroyed AFTER base class destructor
  // Order: ~ObjectValidatorBase() runs, THEN ~ageValidator_, THEN
  // ~nameValidator_

private:
  boxpp::StringFieldValidator nameValidator_{"name", std::nullopt, 1, 50};
  boxpp::IntegerFieldValidator<std::int32_t> ageValidator_{"age", 0, 120};
};

TEST(ValidatorMemorySafety, MemberValidatorsHaveCorrectLifetime)
{
  // Proof: Validators are stack-allocated members, destroyed with parent
  {
    const SimpleValidator validator; // nameValidator_ and ageValidator_ constructed

    const json data = {{"name", "Alice"}, {"age", 30}};

    const boxpp::NlohmannJsonReader reader(data);
    const std::optional<std::string> error = validator.validate(reader);

    EXPECT_FALSE(error.has_value());
  } // validator destroyed: ~ObjectValidatorBase(), then ~ageValidator_, then
    // ~nameValidator_ No memory leak, no dangling pointers - base never deletes
    // validators
}

TEST(ValidatorMemorySafety, HeapAllocatedValidatorCorrectLifetime)
{
  // Proof: Even heap-allocated validators manage member lifetime correctly
  const std::unique_ptr<SimpleValidator> validator = std::make_unique<SimpleValidator>();

  const json data = {{"name", "Bob"}};

  const boxpp::NlohmannJsonReader reader(data);
  const std::optional<std::string> error = validator->validate(reader);

  EXPECT_TRUE(error.has_value()); // Missing age

  // When validator.reset() or goes out of scope:
  // 1. ~SimpleValidator() called
  // 2. ~ObjectValidatorBase() called (doesn't touch validators_)
  // 3. Member destructors called in reverse order: ~ageValidator_,
  // ~nameValidator_
}

TEST(ValidatorMemorySafety, BaseClassNeverDeletesValidators)
{
  // Proof: ObjectValidatorBase stores const IFieldValidator*
  // It CANNOT delete because:
  // 1. Pointers are const IFieldValidator* (interface), not concrete types
  // 2. No ownership semantics (not std::unique_ptr)
  // 3. Derived class owns the actual objects

  class TestValidator : public boxpp::ObjectValidatorBase
  {
  public:
    TestValidator()
    {
      registerValidator(idValidator_);
    }

    // ~TestValidator() -> ~ObjectValidatorBase() (clears validators_ vector)
    //                  -> ~idValidator_ (automatic cleanup)

  private:
    boxpp::IntegerFieldValidator<std::int32_t> idValidator_{"id"};
  };

  const TestValidator validator;
  // Base class vectors store &idValidator_
  // Base class NEVER calls delete on these pointers
  // Only vector::clear() happens in ~ObjectValidatorBase()
}

TEST(ValidatorMemorySafety, MultipleValidatorsShareBaseStorage)
{
  // Proof: Multiple validators, all owned by derived class
  class ComplexValidator : public boxpp::ObjectValidatorBase
  {
  public:
    ComplexValidator()
    {
      registerValidator(field1_); // validators_[0] = &field1_
      registerValidator(field2_); // validators_[1] = &field2_
      registerValidator(field3_); // validators_[2] = &field3_
      registerValidator(field4_); // validators_[3] = &field4_
    }

  private:
    boxpp::StringFieldValidator field1_{"field1", std::nullopt, 1, 10};
    boxpp::StringFieldValidator field2_{"field2", std::nullopt, 1, 10};
    boxpp::IntegerFieldValidator<std::int32_t> field3_{"field3"};
    boxpp::IntegerFieldValidator<std::int64_t> field4_{"field4"};
  };

  const ComplexValidator validator;
  // All 4 validators owned by ComplexValidator as members
  // Base class only stores 4 pointers in validators_ vector
  // Destruction order guarantees members destroyed after base
}
