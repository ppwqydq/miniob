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
// Created by Wangyunlai on 2023/6/13.
//

#include "common/log/log.h"
#include "common/types.h"
#include "sql/stmt/create_table_stmt.h"
#include "event/sql_debug.h"
#include "sql/stmt/select_stmt.h"

RC CreateTableStmt::create(Db *db, const CreateTableSqlNode &create_table, Stmt *&stmt)
{
  StorageFormat storage_format = get_storage_format(create_table.storage_format.c_str());
  if (storage_format == StorageFormat::UNKNOWN_FORMAT) {
    return RC::INVALID_ARGUMENT;
  }
  stmt = new CreateTableStmt(
      create_table.relation_name, create_table.attr_infos, create_table.primary_keys, storage_format);
  sql_debug("create table statement: table name %s", create_table.relation_name.c_str());
  return RC::SUCCESS;
}

RC CreateTableStmt::create(Db *db, const CreateTableSqlNode &create_table, Stmt *&stmt, SelectSqlNode &select_sql_node)
{
  // 1. 复用上面的逻辑，先创建表结构对象
  RC rc = create(db, create_table, stmt);
  if (rc != RC::SUCCESS) {
    return rc;
  }

  // 2. 将 stmt 转换回 CreateTableStmt 指针
  CreateTableStmt *ct_stmt = dynamic_cast<CreateTableStmt *>(stmt);
  if (nullptr == ct_stmt) {
    LOG_WARN("Internal error: stmt is not CreateTableStmt");
    return RC::INTERNAL;
  }

  // 3. 处理子查询逻辑：将 SelectSqlNode 转换为 SelectStmt
  Stmt *select_stmt = nullptr;
  rc                = SelectStmt::create(db, select_sql_node, select_stmt);
  if (rc != RC::SUCCESS) {
    LOG_WARN("Failed to create select stmt for CTAS");
    // 如果 select 创建失败，要把之前创建好的 create table stmt 也销毁掉，防止内存泄漏
    delete stmt;
    stmt = nullptr;
    return rc;
  }

  // 4. 将生成的 select_stmt 挂载到 create_table_stmt 上
  ct_stmt->set_select_stmt(select_stmt);

  return RC::SUCCESS;
}

StorageFormat CreateTableStmt::get_storage_format(const char *format_str)
{
  StorageFormat format = StorageFormat::UNKNOWN_FORMAT;
  if (strlen(format_str) == 0) {
    format = StorageFormat::ROW_FORMAT;
  } else if (0 == strcasecmp(format_str, "ROW")) {
    format = StorageFormat::ROW_FORMAT;
  } else if (0 == strcasecmp(format_str, "PAX")) {
    format = StorageFormat::PAX_FORMAT;
  } else {
    format = StorageFormat::UNKNOWN_FORMAT;
  }
  return format;
}
