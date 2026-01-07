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
// Created by Wangyunlai on 2022/5/22.
//

#include "sql/stmt/insert_stmt.h"
#include "common/log/log.h"
#include "storage/db/db.h"
#include "storage/table/table.h"
#include "sql/parser/parse_defs.h"  // 必须包含这个以访问 InsertSqlNode

// 构造函数：直接复制 vector
InsertStmt::InsertStmt(Table *table, const std::vector<std::vector<Value>> &values_list)
    : table_(table), values_list_(values_list)
{}

RC InsertStmt::create(Db *db, const InsertSqlNode &inserts, Stmt *&stmt)
{
  const char *table_name = inserts.relation_name.c_str();

  // 注意：这里要把 inserts.values 改为 inserts.values_list
  // 前提是你已经在 parse_defs.h 里修改了 InsertSqlNode
  if (nullptr == db || nullptr == table_name || inserts.values_list.empty()) {
    LOG_WARN("invalid argument. db=%p, table_name=%p, rows=%d",
         db, table_name, static_cast<int>(inserts.values_list.size()));
    return RC::INVALID_ARGUMENT;
  }

  // check whether the table exists
  Table *table = db->find_table(table_name);
  if (nullptr == table) {
    LOG_WARN("no such table. db=%s, table_name=%s", db->name(), table_name);
    return RC::SCHEMA_TABLE_NOT_EXIST;
  }

  // 获取表定义的字段数量
  const TableMeta &table_meta = table->table_meta();
  const int        field_num  = table_meta.field_num() - table_meta.sys_field_num();

  // 关键逻辑修改：遍历每一行，检查字段数量是否匹配
  const auto &values_list = inserts.values_list;
  for (size_t i = 0; i < values_list.size(); i++) {
    const int value_num = static_cast<int>(values_list[i].size());
    if (field_num != value_num) {
      LOG_WARN("schema mismatch at row %d. value num=%d, field num in schema=%d", 
            static_cast<int>(i), value_num, field_num);
      return RC::SCHEMA_FIELD_MISSING;
    }
  }

  // 创建 Stmt 对象
  stmt = new InsertStmt(table, values_list);
  return RC::SUCCESS;
}