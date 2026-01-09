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
// Created by Wangyunlai on 2022/6/6.
//

#include "sql/stmt/select_stmt.h"
#include "common/lang/string.h"
#include "common/log/log.h"
#include "sql/stmt/filter_stmt.h"
#include "storage/db/db.h"
#include "storage/table/table.h"
#include "sql/parser/expression_binder.h"

using namespace std;
using namespace common;

SelectStmt::~SelectStmt()
{
  if (filter_stmt_)
    delete filter_stmt_;

  // 清理 vector
  for (auto *stmt : join_filter_stmts_) {
    if (stmt)
      delete stmt;
  }
  join_filter_stmts_.clear();
}

RC SelectStmt::create(Db *db, SelectSqlNode &select_sql, Stmt *&stmt)
{
  if (nullptr == db) {
    LOG_WARN("invalid argument. db is null");
    return RC::INVALID_ARGUMENT;
  }

  BinderContext binder_context;

  // 1. 收集所有表（FROM的表 + JOIN的表）
  vector<Table *>                tables;
  unordered_map<string, Table *> table_map;

  // 添加第一个表（FROM后的表）
  for (size_t i = 0; i < select_sql.relations.size(); i++) {
    const char *table_name = select_sql.relations[i].c_str();
    if (nullptr == table_name) {
      LOG_WARN("invalid argument. relation name is null. index=%d", i);
      return RC::INVALID_ARGUMENT;
    }

    Table *table = db->find_table(table_name);
    if (nullptr == table) {
      LOG_WARN("no such table. db=%s, table_name=%s", db->name(), table_name);
      return RC::SCHEMA_TABLE_NOT_EXIST;
    }

    binder_context.add_table(table);
    tables.push_back(table);
    table_map.insert({table_name, table});
  }

  // 新增：添加JOIN的表
  for (size_t i = 0; i < select_sql.join_tables.size(); i++) {
    const char *table_name = select_sql.join_tables[i].relation_name.c_str();
    if (nullptr == table_name) {
      LOG_WARN("invalid argument. join table name is null. index=%d", i);
      return RC::INVALID_ARGUMENT;
    }

    Table *table = db->find_table(table_name);
    if (nullptr == table) {
      LOG_WARN("no such table in join. db=%s, table_name=%s", db->name(), table_name);
      return RC::SCHEMA_TABLE_NOT_EXIST;
    }

    binder_context.add_table(table);
    tables.push_back(table);
    table_map.insert({table_name, table});
  }

  // 2. 处理查询表达式
  vector<unique_ptr<Expression>> bound_expressions;
  ExpressionBinder               expression_binder(binder_context);

  for (unique_ptr<Expression> &expression : select_sql.expressions) {
    RC rc = expression_binder.bind_expression(expression, bound_expressions);
    if (OB_FAIL(rc)) {
      LOG_INFO("bind expression failed. rc=%s", strrc(rc));
      return rc;
    }
  }

  // 3. 处理GROUP BY
  vector<unique_ptr<Expression>> group_by_expressions;
  for (unique_ptr<Expression> &expression : select_sql.group_by) {
    RC rc = expression_binder.bind_expression(expression, group_by_expressions);
    if (OB_FAIL(rc)) {
      LOG_INFO("bind expression failed. rc=%s", strrc(rc));
      return rc;
    }
  }

  Table *default_table = nullptr;
  if (tables.size() == 1) {
    default_table = tables[0];
  }

  // 4. 创建WHERE条件的FilterStmt
  FilterStmt *filter_stmt = nullptr;
  RC          rc          = FilterStmt::create(db,
      default_table,
      &table_map,
      select_sql.conditions.data(),
      static_cast<int>(select_sql.conditions.size()),
      filter_stmt);
  if (rc != RC::SUCCESS) {
    LOG_WARN("cannot construct filter stmt");
    return rc;
  }

  // 逐个表处理 JOIN 条件
  vector<FilterStmt *> join_filter_stmts;

  // 遍历 select_sql.join_tables (注意：这里对应 tables_[1] 开始的表)
  for (const auto &join_node : select_sql.join_tables) {
    FilterStmt *current_join_filter = nullptr;

    // 如果该 Join 操作有 ON 条件
    if (!join_node.conditions.empty()) {
      // 这里的 table_map 包含了所有表，足以支持解析
      RC rc = FilterStmt::create(
          db, nullptr, &table_map, join_node.conditions.data(), join_node.conditions.size(), current_join_filter);
      if (rc != RC::SUCCESS) {
        LOG_WARN("cannot construct individual join filter stmt");
        // 记得清理已创建的资源，这里略过简单的错误处理
        return rc;
      }
    }
    // 注意：即使条件为空，也要 push 一个 nullptr 占位，保证索引对应
    join_filter_stmts.push_back(current_join_filter);
  }

  SelectStmt *select_stmt = new SelectStmt();
  select_stmt->tables().swap(tables);
  select_stmt->query_expressions_.swap(bound_expressions);
  select_stmt->filter_stmt_ = filter_stmt;

  // 赋值
  select_stmt->join_filter_stmts_.swap(join_filter_stmts);

  select_stmt->group_by_.swap(group_by_expressions);
  stmt = select_stmt;
  return RC::SUCCESS;
}