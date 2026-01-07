/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

//
// Created by Wangyunlai on 2024/05/29.
//

#include "sql/expr/aggregator.h"

// SumAggregator 实现
RC SumAggregator::accumulate(const Value &value)
{
  // 修改: 使用 attr_type() 判断是否为 UNDEFINED (即 NULL)
  if (value.attr_type() == AttrType::UNDEFINED) {
    return RC::SUCCESS;  // 跳过 NULL 值
  }

  if (value_.attr_type() == AttrType::UNDEFINED) {
    value_ = value;
    return RC::SUCCESS;
  }

  Value::add(value_, value, value_);
  return RC::SUCCESS;
}

RC SumAggregator::evaluate(Value &result)
{
  result = value_;
  if (result.attr_type() == AttrType::UNDEFINED) {
    // 修改: 使用 set_type 设置为 NULL
    result.set_type(AttrType::UNDEFINED);  // 如果没有累积任何值，返回 NULL
  }
  return RC::SUCCESS;
}

// CountAggregator 实现
RC CountAggregator::accumulate(const Value &value)
{
  // count(*) 或 count(1) 会传入非 NULL 值，所有行都计数
  // count(field) 会传入字段值，NULL 不计数
  // 修改: 判断是否不为 NULL
  if (value.attr_type() != AttrType::UNDEFINED) {
    count_++;
  }
  return RC::SUCCESS;
}

RC CountAggregator::evaluate(Value &result)
{
  result.set_int(count_);
  return RC::SUCCESS;
}

// MaxAggregator 实现
RC MaxAggregator::accumulate(const Value &value)
{
  // 修改: 判断 NULL
  if (value.attr_type() == AttrType::UNDEFINED) {
    return RC::SUCCESS;  // 跳过 NULL 值
  }

  if (!has_value_) {
    value_     = value;
    has_value_ = true;
    return RC::SUCCESS;
  }

  if (value.compare(value_) > 0) {
    value_ = value;
  }
  return RC::SUCCESS;
}

RC MaxAggregator::evaluate(Value &result)
{
  if (has_value_) {
    result = value_;
  } else {
    // 修改: 设置为 NULL
    result.set_type(AttrType::UNDEFINED);  // 如果没有值，返回 NULL
  }
  return RC::SUCCESS;
}

// MinAggregator 实现
RC MinAggregator::accumulate(const Value &value)
{
  // 修改: 判断 NULL
  if (value.attr_type() == AttrType::UNDEFINED) {
    return RC::SUCCESS;  // 跳过 NULL 值
  }

  if (!has_value_) {
    value_     = value;
    has_value_ = true;
    return RC::SUCCESS;
  }

  if (value.compare(value_) < 0) {
    value_ = value;
  }
  return RC::SUCCESS;
}

RC MinAggregator::evaluate(Value &result)
{
  if (has_value_) {
    result = value_;
  } else {
    // 修改: 设置为 NULL
    result.set_type(AttrType::UNDEFINED);  // 如果没有值，返回 NULL
  }
  return RC::SUCCESS;
}

// AvgAggregator 实现
RC AvgAggregator::accumulate(const Value &value)
{
  // 修改: 判断 NULL
  if (value.attr_type() == AttrType::UNDEFINED) {
    return RC::SUCCESS;  // 跳过 NULL 值
  }

  // 将值转换为 double 进行累加
  double num_value = 0.0;
  if (value.attr_type() == AttrType::INTS) {
    num_value = static_cast<double>(value.get_int());
  } else if (value.attr_type() == AttrType::FLOATS) {
    num_value = static_cast<double>(value.get_float());
  } else {
    return RC::INVALID_ARGUMENT;  // AVG 只支持数值类型
  }

  sum_ += num_value;
  count_++;
  return RC::SUCCESS;
}

RC AvgAggregator::evaluate(Value &result)
{
  if (count_ == 0) {
    // 修改: 设置为 NULL
    result.set_type(AttrType::UNDEFINED);  // 没有值，返回 NULL
  } else {
    float avg = static_cast<float>(sum_ / count_);
    result.set_float(avg);
  }
  return RC::SUCCESS;
}