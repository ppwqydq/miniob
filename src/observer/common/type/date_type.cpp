/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2. */

#include "common/type/date_type.h"
#include "common/value.h"
#include "common/log/log.h"
#include "common/lang/sstream.h"
#include <cstdio>
#include <cstring>

int DateType::compare(const Value &left, const Value &right) const
{
  // 此时 left 一定是 DATES 类型（来自表记录）
  int left_val  = left.get_date();
  int right_val = 0;

  if (right.attr_type() == AttrType::DATES) {
    right_val = right.get_date();
  } else if (right.attr_type() == AttrType::CHARS) {
    // 关键点：如果右边是字符串，先解析它
    right_val = parse_date(right.get_string().c_str());
    if (right_val == -1) {
      // 如果右边不是合法日期字符串，认为二者永远不相等
      return -1;
    }
  } else {
    return -1;
  }

  if (left_val < right_val)
    return -1;
  if (left_val > right_val)
    return 1;
  return 0;
}

RC DateType::cast_to(const Value &val, AttrType type, Value &result) const
{
  switch (type) {
    case AttrType::CHARS: {
      // Date -> String (原本有的)
      string str = format_date(val.get_date());
      result.set_string(str.c_str());
      return RC::SUCCESS;
    }

    // 【新增 1】自我转换 (Date -> Date)
    // 这是“等值转换”中最容易漏掉的。如果没有这个，系统拿到 Date 想转 Date 就会报错。
    case AttrType::DATES: {
      result.set_date(val.get_date());
      return RC::SUCCESS;
    }

    // 【新增 2】Date -> Int
    // 因为 Date 底层就是 Int，有些底层算子可能会直接要 Int 值
    case AttrType::INTS: {
      result.set_int(val.get_date());
      return RC::SUCCESS;
    }
    default: return RC::UNIMPLEMENTED;
  }
}

RC DateType::set_value_from_str(Value &val, const string &data) const
{
  int date_value = parse_date(data.c_str());
  if (date_value == -1) {
    LOG_WARN("invalid date format: %s", data.c_str());
    return RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }
  val.set_date(date_value);
  return RC::SUCCESS;
}

RC DateType::to_string(const Value &val, string &result) const
{
  // 使用 get_date() 公共接口
  result = format_date(val.get_date());
  return RC::SUCCESS;
}

// ==================== 静态辅助函数 ====================

bool DateType::is_leap_year(int year) { return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0); }

int DateType::get_days_in_month(int year, int month)
{
  static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

  if (month < 1 || month > 12) {
    return 0;
  }

  if (month == 2 && is_leap_year(year)) {
    return 29;
  }

  return days[month - 1];
}

bool DateType::is_valid_date(int year, int month, int day)
{
  // 检查年份范围：1970-2038
  if (year < 1970 || year > 2038) {
    return false;
  }

  // 检查月份
  if (month < 1 || month > 12) {
    return false;
  }

  // 检查日期
  if (day < 1 || day > get_days_in_month(year, month)) {
    return false;
  }

  return true;
}

int DateType::parse_date(const char *date_str)
{
  if (date_str == nullptr)
    return -1;

  int         year = 0, month = 0, day = 0;
  const char *str = date_str;

  // 1. 跳过开头所有非数字字符（包括单双引号）
  while (*str && !isdigit(*str)) {
    str++;
  }

  // 2. 使用 sscanf 解析数字。sscanf 会在遇到第一个非数字且不匹配格式的字符时停止
  // 比如 "2020-1-1'" 匹配完最后一个 1 后看到 ' 会自动停止，这是安全的
  int matched = sscanf(str, "%d-%d-%d", &year, &month, &day);

  if (matched != 3) {
    LOG_WARN("failed to parse date: %s", date_str);
    return -1;
  }

  if (!is_valid_date(year, month, day)) {
    return -1;
  }

  return year * 10000 + month * 100 + day;
}

string DateType::format_date(int date_value)
{
  int year  = date_value / 10000;
  int month = (date_value / 100) % 100;
  int day   = date_value % 100;

  char buf[16];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02d", year, month, day);
  return string(buf);
}