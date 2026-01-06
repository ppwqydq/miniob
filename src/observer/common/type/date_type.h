/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2. */

#pragma once

#include "common/type/data_type.h"
#include "common/sys/rc.h"

/**
 * @brief 日期类型
 * @ingroup DataType
 * @details 存储格式：int32，使用YYYYMMDD格式（如20200910表示2020-09-10）
 * 支持范围：1970-01-01 到 2038-02-xx
 */
class DateType : public DataType
{
public:
  DateType() : DataType(AttrType::DATES) {}
  virtual ~DateType() = default;

  int compare(const Value &left, const Value &right) const override;

  RC cast_to(const Value &val, AttrType type, Value &result) const override;

  RC set_value_from_str(Value &val, const string &data) const override;

  RC to_string(const Value &val, string &result) const override;

  int cast_cost(AttrType type) override
  {
    if (type == AttrType::DATES) {
      return 0;  // 转自己，代价为0
    }
    if (type == AttrType::INTS) {
      return 1;  // 转整数，代价极低
    }
    if (type == AttrType::CHARS) {
      return 10;  // 转字符串，代价稍高（涉及内存分配和格式化）
    }
    return INT32_MAX;  // 其他类型不可转
  }

public:
  /**
   * @brief 从字符串解析日期，支持 'YYYY-MM-DD' 或 'YYYY-M-D' 格式
   * @return 成功返回YYYYMMDD格式的int值，失败返回-1
   */
  static int parse_date(const char *date_str);

  /**
   * @brief 验证日期是否合法
   */
  static bool is_valid_date(int year, int month, int day);

  /**
   * @brief 判断是否闰年
   */
  static bool is_leap_year(int year);

  /**
   * @brief 获取某月的天数
   */
  static int get_days_in_month(int year, int month);

  /**
   * @brief 将YYYYMMDD格式转换为 'YYYY-MM-DD' 字符串
   */
  static string format_date(int date_value);
};