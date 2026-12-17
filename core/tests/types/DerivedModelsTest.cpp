// Model derivation: spec/models/Animal.yaml ← Dog.yaml (type: Animal) ← Puppy.yaml (type: Dog).
// Derived models inherit every field, narrow inherited ones and add their own;
// the only conversion to an ancestor is the explicit, always-successful to<Ancestor>(), by
// value, which a derived model has for every ancestor up its `type:` chain.

#include "models/AnimalValidator.hpp"
#include "models/DogValidator.hpp"
#include "models/PetValidator.hpp"
#include "models/PuppyValidator.hpp"
#include "support/NlohmannAccess.hpp"

#include <chrono>
#include <string>
#include <utility>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <type_traits>

// No implicit conversions between a model and its parent, in either direction.
static_assert(!std::is_convertible_v<Dog, Animal>);
static_assert(!std::is_convertible_v<Animal, Dog>);
static_assert(!std::is_convertible_v<Puppy, Dog>);
// Siblings: a Pet and a Dog are both Animals, neither is the other.
static_assert(!std::is_convertible_v<Pet, Dog>);
static_assert(!std::is_convertible_v<Dog, Pet>);
// The narrowed field types:
static_assert(std::is_same_v<std::decay_t<decltype(std::declval<Dog>().id())>, boxpp::UserId>);
static_assert(std::is_same_v<std::decay_t<decltype(std::declval<Dog>().legs())>, uint8_t>); // was optional
static_assert(std::is_same_v<std::decay_t<decltype(std::declval<Animal>().legs())>, std::optional<uint8_t>>);
static_assert(std::is_same_v<std::decay_t<decltype(std::declval<Animal>().id())>, uint64_t>);

namespace
{

nlohmann::json dogJson()
{
  return nlohmann::json{
    {"id", 7},
    {"name", "Rex"},
    {"legs", 4},
    {"nickname", "rexy"},
    {"born_at", 1600000000123},
    {"breed", "border-collie"},
    {"friends", {1, 2}},
  };
}

template<typename Validator>
auto fromJson(const nlohmann::json& j)
{
  return Validator::template create<boxpp::NlohmannJsonReader>(j.dump());
}

} // namespace

TEST(DerivedModelsTest, DogHasInheritedAndOwnFields)
{
  const auto [dog, error] = fromJson<DogValidator>(dogJson());
  ASSERT_TRUE(dog) << error.value_or("");
  EXPECT_EQ(dog->id().value(), 7u);
  EXPECT_EQ(dog->name(), "Rex");
  EXPECT_EQ(dog->legs(), 4);
  EXPECT_EQ(dog->nickname().value_or(""), "rexy");
  ASSERT_TRUE(dog->born_at().has_value());
  EXPECT_EQ(dog->born_at()->time_since_epoch(), std::chrono::milliseconds(1600000000123));
  EXPECT_EQ(dog->breed().value(), "border-collie");
  ASSERT_EQ(dog->friends().size(), 2u);
}

TEST(DerivedModelsTest, DogEnforcesWhatItNarrows)
{
  struct Case
  {
    const char* field;
    nlohmann::json value;
  };

  for (const auto& c : {Case{"name", "rex"},                // Dog: must start with a capital
                        Case{"name", std::string(33, 'A')}, // Dog: maxLength 32 (Animal: 64)
                        Case{"legs", 5},                    // Dog: maximum 4
                        Case{"id", 0}})                     // UserId: minimum 1
  {
    auto j = dogJson();
    boxpp::test::setMember(j, c.field, c.value);
    const auto [dog, error] = fromJson<DogValidator>(j);
    EXPECT_FALSE(dog) << c.field << " = " << c.value.dump() << " was accepted by Dog";
    ASSERT_TRUE(error.has_value());
    EXPECT_NE(error->find(c.field), std::string::npos) << *error;

    // …while the same value is fine for Animal (it only narrows in Dog)
    if (std::string(c.field) != "id")
    {
      const auto animalJson          = j;
      const auto [animal, animalErr] = fromJson<AnimalValidator>(animalJson);
      EXPECT_TRUE(animal) << c.field << ": " << animalErr.value_or("");
    }
  }

  auto missingLegs = dogJson();
  missingLegs.erase("legs"); // optional in Animal, required in Dog
  EXPECT_FALSE(fromJson<DogValidator>(missingLegs).model);
  EXPECT_TRUE(fromJson<AnimalValidator>(missingLegs).model);
}

TEST(DerivedModelsTest, ToAnimalIsTheExplicitUpcast)
{
  const auto [dog, error] = fromJson<DogValidator>(dogJson());
  ASSERT_TRUE(dog) << error.value_or("");

  const Animal animal = DogValidator::toAnimal(*dog);
  EXPECT_EQ(animal.id(), 7u); // UserId → u64
  EXPECT_EQ(animal.name(), "Rex");
  EXPECT_EQ(animal.legs(), std::optional<uint8_t>(4)); // u8 → optional<u8>
  EXPECT_EQ(animal.nickname(), dog->nickname());
  EXPECT_EQ(animal.born_at(), dog->born_at());
}

TEST(DerivedModelsTest, ToAnimalCarriesANestedModel)
{
  auto withHome = dogJson();
  boxpp::test::setMember(withHome,
                         "home",
                         nlohmann::json{
                           {"city", "Springfield"},
                         });

  const auto [dog, error] = fromJson<DogValidator>(withHome);
  ASSERT_TRUE(dog) << error.value_or("");
  const Animal animal = DogValidator::toAnimal(*dog);
  ASSERT_TRUE(animal.home().has_value());
  EXPECT_EQ(animal.home()->city(), "Springfield");
  EXPECT_EQ(animal.home(), dog->home()) << "the parent holds an equal copy";
  EXPECT_NE(&*animal.home(), &*dog->home()) << "the parent gets its own copy";

  const auto [homeless, err2] = fromJson<DogValidator>(dogJson());
  ASSERT_TRUE(homeless) << err2.value_or("");
  EXPECT_FALSE(DogValidator::toAnimal(*homeless).home().has_value()) << "an absent nested model stays absent";
}

TEST(DerivedModelsTest, PuppyIsTwoLevelsDeep)
{
  auto j = dogJson();
  boxpp::test::setMember(j, "age_weeks", 10);
  const auto [puppy, error] = fromJson<PuppyValidator>(j);
  ASSERT_TRUE(puppy) << error.value_or("");
  EXPECT_EQ(puppy->age_weeks(), 10);

  const Dog dog = PuppyValidator::toDog(*puppy);
  EXPECT_EQ(dog.breed(), puppy->breed());
  EXPECT_EQ(DogValidator::toAnimal(dog).id(), 7u);

  // Puppy narrows name again: at least 2 characters
  boxpp::test::setMember(j, "name", "R");
  EXPECT_FALSE(fromJson<PuppyValidator>(j).model);
  EXPECT_TRUE(fromJson<DogValidator>(j).model);
}

TEST(DerivedModelsTest, WritesInheritedAndOwnFields)
{
  const auto [dog, err] = fromJson<DogValidator>(dogJson());
  ASSERT_TRUE(dog) << err.value_or("");
  const auto written = DogValidator::write<nlohmann::json>(*dog, "application/json");
  ASSERT_FALSE(written.error.has_value()) << *written.error;
  ASSERT_TRUE(written.data.has_value());
  EXPECT_EQ(boxpp::test::memberOf(*written.data, "id"), 7);
  EXPECT_EQ(boxpp::test::memberOf(*written.data, "breed"), "border-collie");
  EXPECT_EQ(boxpp::test::memberOf(*written.data, "born_at"), 1600000000123);
}

TEST(DerivedModelsTest, ModelWithoutOwnFieldsIsStillItsOwnType)
{
  // Pet: type: Animal, no properties — the same fields, a different type
  auto j = dogJson();
  j.erase("legs");
  const auto [pet, error] = fromJson<PetValidator>(j);
  ASSERT_TRUE(pet) << error.value_or("");
  EXPECT_FALSE(pet->legs().has_value()); // optional, as in Animal

  const Animal animal = PetValidator::toAnimal(*pet);
  EXPECT_EQ(animal.name(), pet->name());
}

TEST(DerivedModelsTest, PuppyConvertsToEveryAncestor)
{
  // Puppy → Dog → Animal: a to<Ancestor>() for each, by value, without going through Dog
  static_assert(std::is_same_v<decltype(PuppyValidator::toDog(std::declval<const Puppy&>())), Dog>);
  static_assert(std::is_same_v<decltype(PuppyValidator::toAnimal(std::declval<const Puppy&>())), Animal>);

  auto j = dogJson();
  boxpp::test::setMember(j, "age_weeks", 10);
  boxpp::test::setMember(j,
                         "home",
                         nlohmann::json{
                           {"city", "Springfield"},
                         });

  const auto [puppy, error] = fromJson<PuppyValidator>(j);
  ASSERT_TRUE(puppy) << error.value_or("");

  const Animal animal = PuppyValidator::toAnimal(*puppy);
  EXPECT_EQ(animal.id(), 7u); // UserId → u64, two levels up
  EXPECT_EQ(animal.name(), "Rex");
  EXPECT_EQ(animal.legs(), std::optional<uint8_t>(4)); // u8 → optional<u8>
  EXPECT_EQ(animal.nickname(), puppy->nickname());
  EXPECT_EQ(animal.born_at(), puppy->born_at());
  EXPECT_EQ(animal.home(), puppy->home());
  EXPECT_EQ(animal, DogValidator::toAnimal(PuppyValidator::toDog(*puppy))) << "the same Animal either way";
}
