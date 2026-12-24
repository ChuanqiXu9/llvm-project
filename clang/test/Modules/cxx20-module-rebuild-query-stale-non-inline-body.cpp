// Prototype reproducer for a stale BMI chain through a non-inline member body.
//
// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

//--- flags-v1.cppm
export module Framework:flags;

export class FlagManager {
public:
  bool get_existing(bool fallback) const { return fallback; }
};

export FlagManager *global_flags();

//--- flags-v2.cppm
export module Framework:flags;

export class FlagManager {
public:
  int inserted_one = 1;
  int inserted_two = 2;
  int get_inserted_one() const { return 1; }
  int get_inserted_two() const { return 2; }
  bool get_existing(bool fallback) const { return fallback; }
};

export FlagManager *global_flags();

//--- framework.cppm
export module Framework;
export import :flags;

//--- storage.cppm
export module Holo:storage;
import Framework;

export class StorageOptionsManager {
public:
  bool existing() const { return global_flags()->get_existing(true); }
};

//--- horn.cppm
export module Holo:horn;
import :storage;

export class HornOptionsManager : public StorageOptionsManager {};

//--- version-v1.cppm
export module Holo:version;
import :horn;

export class Version {
public:
  bool read(const HornOptionsManager &options) const {
    return options.existing();
  }
};

//--- version-v2.cppm
export module Holo:version;
import :horn;

export struct ColstoreLevelFileCount {
  int level0 = 0;
  int level1 = 0;
  void add(int level) {
    if (level == 0)
      ++level0;
    else
      ++level1;
  }
};

export struct VersionStorageFileCount {
  int disk = 0;
  ColstoreLevelFileCount colstore;
};

export class Version {
public:
  bool read(const HornOptionsManager &options) const {
    return options.existing();
  }
};

//--- query-dummy.cpp
int dummy();
