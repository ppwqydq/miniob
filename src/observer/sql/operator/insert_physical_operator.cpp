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
// Created by WangYunlai on 2021/6/9.
//

#include "sql/operator/insert_physical_operator.h"
#include "sql/stmt/insert_stmt.h"
#include "storage/table/table.h"
#include "storage/trx/trx.h"
#include "common/log/log.h"

using namespace std;

// 构造函数适配
InsertPhysicalOperator::InsertPhysicalOperator(Table *table, std::vector<std::vector<Value>> values)
    : table_(table), values_(std::move(values))
{}

// 修改 open 函数：实现原子性插入
RC InsertPhysicalOperator::open(Trx *trx)
{
  std::vector<Record> records;
  records.resize(values_.size());

  RC rc = RC::SUCCESS;
  for (int i = 0; i < values_.size(); ++i) {
    auto &rcd = records[i];

    // 1. 尝试构建 Record
    rc = table_->make_record(static_cast<int>(values_[i].size()), values_[i].data(), rcd);

    // [修复点 1] 如果构建 Record 失败（比如类型错误），也必须回滚之前插入的行！
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to make record. rc=%s", strrc(rc));

      // 执行回滚：把 0 到 i-1 行的数据删掉
      for (int j = i - 1; j >= 0; j--) {
        trx->delete_record(table_, records[j]);
      }
      return rc;
    }

    // 2. 尝试插入 Record
    rc = trx->insert_record(table_, rcd);

    // [修复点 2] 如果插入底层存储失败（比如主键冲突），回滚之前插入的行
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to insert record by transaction. rc=%s", strrc(rc));

      // 执行回滚：把 0 到 i-1 行的数据删掉
      for (int j = i - 1; j >= 0; j--) {
        trx->delete_record(table_, records[j]);
      }
      return rc;
    }
  }
  return RC::SUCCESS;
}

RC InsertPhysicalOperator::next() { return RC::RECORD_EOF; }

RC InsertPhysicalOperator::close() { return RC::SUCCESS; }