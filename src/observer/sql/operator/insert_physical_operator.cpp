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

// 2. 修改 open 函数：实现原子性插入
RC InsertPhysicalOperator::open(Trx *trx)
{
  // 这里使用了 values_，如果头文件没定义，就会报你现在的错误
  std::vector<Record> records;
  records.resize(values_.size());

  RC rc = RC::SUCCESS;
  for (size_t i = 0; i < values_.size(); ++i) {
    auto &rcd = records[i];

    // 制作 Record
    rc = table_->make_record(static_cast<int>(values_[i].size()), values_[i].data(), rcd);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to make record. rc=%s", strrc(rc));
      return rc;
    }

    // 插入 Record
    rc = trx->insert_record(table_, rcd);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to insert record. rc=%s", strrc(rc));

      // --- 回滚逻辑 ---
      // 只要有一条失败，就把前面成功的全部删除
      RC rc2 = RC::SUCCESS;
      for (int j = (int)i - 1; j >= 0; j--) {
        rc2 = trx->delete_record(table_, records[j]);
        if (RC::SUCCESS != rc2) {
          LOG_WARN("failed to rollback record. rc=%s", strrc(rc2));
        }
      }
      return rc;  // 返回错误，导致整个语句失败
    }
  }
  return RC::SUCCESS;
}

RC InsertPhysicalOperator::next() { return RC::RECORD_EOF; }

RC InsertPhysicalOperator::close() { return RC::SUCCESS; }