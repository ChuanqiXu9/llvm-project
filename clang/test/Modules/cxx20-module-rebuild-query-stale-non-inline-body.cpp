// Prototype reproducer for a stale BMI chain through a non-inline member body.
//
// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

//--- flags-v1.cppm
export module Base:flags;

export class OptionSet {
public:
  bool get_existing(bool fallback) const { return fallback; }
};

export OptionSet *global_options();

//--- flags-v2.cppm
export module Base:flags;

export class OptionSet {
public:
  int inserted_one = 1;
  int inserted_two = 2;
  int get_inserted_one() const { return 1; }
  int get_inserted_two() const { return 2; }
  bool get_existing(bool fallback) const { return fallback; }
};

export OptionSet *global_options();

//--- base.cppm
export module Base;
export import :flags;

//--- storage.cppm
export module App:storage;
import Base;

export class StorageOptions {
public:
  bool existing() const { return global_options()->get_existing(true); }
};

//--- layer.cppm
export module App:layer;
import :storage;

export class LayerOptions : public StorageOptions {};

//--- version-v1.cppm
export module App:version;
import :layer;

export class Version {
public:
  bool read(const LayerOptions &options) const {
    return options.existing();
  }
};

//--- version-v2.cppm
export module App:version;
import :layer;

export struct LevelFileCount {
  int level0 = 0;
  int level1 = 0;
  void add(int level) {
    if (level == 0)
      ++level0;
    else
      ++level1;
  }
};

export struct VersionFileCount {
  int disk = 0;
  LevelFileCount levels;
};

export class Version {
public:
  bool read(const LayerOptions &options) const {
    return options.existing();
  }
};

//--- query-dummy.cpp
int dummy();
