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
// Created by Meiyi & Wangyunlai on 2021/5/12.
//

#include "sql/executor/insert_executor.h"

#include "common/log/log.h"
#include "storage/table/table.h"
#include "storage/record/record.h"
#include "sql/stmt/insert_stmt.h"  // 必须包含这个，用于获取解析后的数据
#include "event/sql_event.h"
#include "event/session_event.h"
#include "session/session.h"

RC InsertExecutor::execute(SQLStageEvent *sql_event)
{
  // 1. 获取 Stmt 对象
  Stmt *stmt = sql_event->stmt();
  if (stmt->type() != StmtType::INSERT) {
    LOG_ERROR("insert executor can not run this command: %d", static_cast<int>(stmt->type()));
    return RC::INTERNAL;
  }

  // 2. 转换为 InsertStmt
  InsertStmt *insert_stmt = static_cast<InsertStmt *>(stmt);

  // 3. 获取表对象和事务对象
  Table   *table   = insert_stmt->table();
  Session *session = sql_event->session_event()->session();
  Trx     *trx     = session->current_trx();

  // 4. 获取要插入的数据列表 (这里假设你已经在 InsertStmt 中实现了 values_list)
  // 这里的 values_list 应该是一个 vector<vector<Value>> 类型
  const auto &values_list = insert_stmt->values_list();

  if (values_list.empty()) {
    return RC::SUCCESS;
  }

  RC rc = RC::SUCCESS;

  // 5. 循环插入每一行数据 (实现 Multi-row Insert 的关键)
  for (const auto &values : values_list) {
    Record record;

    // 将 Value 数组转换为二进制 Record 数据
    // make_record 会根据表结构检查字段数量和类型
    rc = table->make_record(values.size(), values.data(), record);
    if (rc != RC::SUCCESS) {
      LOG_ERROR("failed to make record. table=%s, rc=%s", table->name(), strrc(rc));
      return rc;
    }

    // 执行插入操作 (带事务支持)
    rc = table->insert_record_with_trx(record, trx);
    if (rc != RC::SUCCESS) {
      LOG_ERROR("failed to insert record. table=%s, rc=%s", table->name(), strrc(rc));
      return rc;
    }
  }

  return rc;
}