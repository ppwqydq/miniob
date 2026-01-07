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

#pragma once

#include "common/sys/rc.h"

class SQLStageEvent;

/**
 * @brief Insert语句的执行器
 * @ingroup Executor
 */
class InsertExecutor
{
public:
  InsertExecutor()          = default;
  virtual ~InsertExecutor() = default;

  /**
   * @brief 执行 insert 语句
   * @param sql_event SQL事件，包含了Stmt和Session信息
   * @return RC 执行结果
   */
  RC execute(SQLStageEvent *sql_event);
};