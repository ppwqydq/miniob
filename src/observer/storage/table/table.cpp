/* Copyright (c) 2021 Xie Meiyi(xiemeiyi@hust.edu.cn) and OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

//
// Created by Meiyi & Wangyunlai on 2021/5/13.
//

#include <limits.h>
#include <string.h>

#include "common/defs.h"
#include "common/lang/string.h"
#include "common/lang/span.h"
#include "common/lang/algorithm.h"
#include "common/log/log.h"
#include "common/global_context.h"
#include "common/type/date_type.h"
#include "storage/db/db.h"
#include "storage/buffer/disk_buffer_pool.h"
#include "storage/common/condition_filter.h"
#include "storage/common/meta_util.h"
#include "storage/index/bplus_tree_index.h"
#include "storage/index/index.h"
#include "storage/record/record_manager.h"
#include "storage/table/table.h"
#include "storage/trx/trx.h"
#include "storage/record/heap_record_scanner.h"
#include "storage/record/lsm_record_scanner.h"
#include "storage/table/heap_table_engine.h"
#include "storage/table/lsm_table_engine.h"
#

Table::~Table()
{
  if (lob_handler_ != nullptr) {
    delete lob_handler_;
    lob_handler_ = nullptr;
  }
}

RC Table::create(Db *db, int32_t table_id, const char *path, const char *name, const char *base_dir,
    span<const AttrInfoSqlNode> attributes, const vector<string> &primary_keys, StorageFormat storage_format,
    StorageEngine storage_engine)
{
  if (table_id < 0) {
    LOG_WARN("invalid table id. table_id=%d, table_name=%s", table_id, name);
    return RC::INVALID_ARGUMENT;
  }

  if (common::is_blank(name)) {
    LOG_WARN("Name cannot be empty");
    return RC::INVALID_ARGUMENT;
  }
  LOG_INFO("Begin to create table %s:%s", base_dir, name);

  if (attributes.size() == 0) {
    LOG_WARN("Invalid arguments. table_name=%s, attribute_count=%d", name, attributes.size());
    return RC::INVALID_ARGUMENT;
  }

  RC rc = RC::SUCCESS;

  // 使用 table_name.table记录一个表的元数据
  // 判断表文件是否已经存在
  int fd = ::open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0) {
    if (EEXIST == errno) {
      LOG_ERROR("Failed to create table file, it has been created. %s, EEXIST, %s", path, strerror(errno));
      return RC::SCHEMA_TABLE_EXIST;
    }
    LOG_ERROR("Create table file failed. filename=%s, errmsg=%d:%s", path, errno, strerror(errno));
    return RC::IOERR_OPEN;
  }

  close(fd);

  // 创建文件
  const vector<FieldMeta> *trx_fields = db->trx_kit().trx_fields();
  if ((rc = table_meta_.init(table_id, name, trx_fields, attributes, primary_keys, storage_format, storage_engine)) !=
      RC::SUCCESS) {
    LOG_ERROR("Failed to init table meta. name:%s, ret:%d", name, rc);
    return rc;  // delete table file
  }

  fstream fs;
  fs.open(path, ios_base::out | ios_base::binary);
  if (!fs.is_open()) {
    LOG_ERROR("Failed to open file for write. file name=%s, errmsg=%s", path, strerror(errno));
    return RC::IOERR_OPEN;
  }

  // 记录元数据到文件中
  table_meta_.serialize(fs);
  fs.close();

  db_ = db;

  string             data_file = table_data_file(base_dir, name);
  BufferPoolManager &bpm       = db->buffer_pool_manager();
  rc                           = bpm.create_file(data_file.c_str());
  if (rc != RC::SUCCESS) {
    LOG_ERROR("Failed to create disk buffer pool of data file. file name=%s", data_file.c_str());
    return rc;
  }

  if (table_meta_.storage_engine() == StorageEngine::HEAP) {
    engine_ = make_unique<HeapTableEngine>(&table_meta_, db_, this);
  } else if (table_meta_.storage_engine() == StorageEngine::LSM) {
    engine_ = make_unique<LsmTableEngine>(&table_meta_, db_, this);
  } else {
    rc = RC::UNSUPPORTED;
    LOG_WARN("Unsupported storage engine type: %d", table_meta_.storage_engine());
    return rc;
  }
  rc = engine_->open();
  if (rc != RC::SUCCESS) {
    LOG_WARN("Failed to open table %s due to engine open failed.", data_file.c_str());
    return rc;
  }

  LOG_INFO("Successfully create table %s:%s", base_dir, name);
  return rc;
}

RC Table::open(Db *db, const char *meta_file, const char *base_dir)
{
  // 加载元数据文件
  fstream fs;
  string  meta_file_path = string(base_dir) + common::FILE_PATH_SPLIT_STR + meta_file;
  fs.open(meta_file_path, ios_base::in | ios_base::binary);
  if (!fs.is_open()) {
    LOG_ERROR("Failed to open meta file for read. file name=%s, errmsg=%s", meta_file_path.c_str(), strerror(errno));
    return RC::IOERR_OPEN;
  }
  if (table_meta_.deserialize(fs) < 0) {
    LOG_ERROR("Failed to deserialize table meta. file name=%s", meta_file_path.c_str());
    fs.close();
    return RC::INTERNAL;
  }
  fs.close();

  db_ = db;

  // // 加载数据文件
  // RC rc = init_record_handler(base_dir);
  // if (rc != RC::SUCCESS) {
  //   LOG_ERROR("Failed to open table %s due to init record handler failed.", base_dir);
  //   // don't need to remove the data_file
  //   return rc;
  // }
  RC rc = RC::SUCCESS;

  if (table_meta_.storage_engine() == StorageEngine::HEAP) {
    engine_ = make_unique<HeapTableEngine>(&table_meta_, db_, this);
  } else if (table_meta_.storage_engine() == StorageEngine::LSM) {
    engine_ = make_unique<LsmTableEngine>(&table_meta_, db_, this);
  } else {
    rc = RC::UNSUPPORTED;
    LOG_ERROR("Unsupported storage engine type: %d", table_meta_.storage_engine());
    return rc;
  }

  rc = engine_->open();
  if (rc != RC::SUCCESS) {
    LOG_ERROR("Failed to open table %s due to engine open failed.", base_dir);
    return rc;
  }

  return rc;
}

RC Table::destroy(const char *dir)
{
  RC rc = RC::SUCCESS;

  // ==================== 第一步：关闭 engine 释放所有资源 ====================
  // 这会关闭所有索引、释放所有文件句柄
  if (engine_) {
    engine_.reset();  // 调用 engine 的析构函数
    LOG_INFO("Engine closed for table %s", name());
  }

  // ==================== 第二步：关闭 BufferPool ====================
  // 必须在删除文件之前关闭，否则文件被占用无法删除
  if (db_) {
    // 关闭数据文件的 BufferPool
    std::string data_file = table_data_file(dir, name());
    rc                    = db_->buffer_pool_manager().close_file(data_file.c_str());
    if (rc != RC::SUCCESS && rc != RC::FILE_NOT_OPENED) {
      LOG_WARN("Failed to close buffer pool for data file, path=%s, rc=%s", 
               data_file.c_str(), strrc(rc));
      // 不要返回错误，继续执行
    }

    // 关闭所有索引文件的 BufferPool
    const int index_num = table_meta_.index_num();
    for (int i = 0; i < index_num; i++) {
      const IndexMeta *index_meta = table_meta_.index(i);
      std::string      index_file = table_index_file(dir, name(), index_meta->name());
      rc                          = db_->buffer_pool_manager().close_file(index_file.c_str());
      if (rc != RC::SUCCESS && rc != RC::FILE_NOT_OPENED) {
        LOG_WARN("Failed to close buffer pool for index file, path=%s, rc=%s", 
                 index_file.c_str(), strrc(rc));
      }
    }
  }

  // ==================== 第三步：删除所有索引文件 ====================
  const int index_num = table_meta_.index_num();
  for (int i = 0; i < index_num; i++) {
    const IndexMeta *index_meta = table_meta_.index(i);
    std::string      index_file = table_index_file(dir, name(), index_meta->name());

    if (unlink(index_file.c_str()) != 0) {
      if (errno != ENOENT) {  // 文件不存在不算错误
        LOG_ERROR("Failed to remove index file, path=%s, errno=%d:%s", 
                  index_file.c_str(), errno, strerror(errno));
        return RC::IOERR_ACCESS;
      }
    } else {
      LOG_INFO("Removed index file: %s", index_file.c_str());
    }
  }

  // ==================== 第四步：删除元数据文件 ====================
  std::string meta_file = table_meta_file(dir, name());
  if (unlink(meta_file.c_str()) != 0) {
    if (errno != ENOENT) {
      LOG_ERROR("Failed to remove meta file, path=%s, errno=%d:%s", 
                meta_file.c_str(), errno, strerror(errno));
      return RC::IOERR_ACCESS;
    }
  } else {
    LOG_INFO("Removed meta file: %s", meta_file.c_str());
  }

  // ==================== 第五步：删除数据文件 ====================
  std::string data_file = table_data_file(dir, name());
  if (unlink(data_file.c_str()) != 0) {
    if (errno != ENOENT) {
      LOG_ERROR("Failed to remove data file, path=%s, errno=%d:%s", 
                data_file.c_str(), errno, strerror(errno));
      return RC::IOERR_ACCESS;
    }
  } else {
    LOG_INFO("Removed data file: %s", data_file.c_str());
  }

  // ==================== 第六步：删除 LOB 文件（可选）====================
  std::string lob_file = table_lob_file(dir, name());
  if (unlink(lob_file.c_str()) != 0) {
    if (errno != ENOENT) {
      // LOB 文件是可选的，删除失败只记录警告
      LOG_WARN("Failed to remove lob file, path=%s, errno=%d:%s", 
               lob_file.c_str(), errno, strerror(errno));
    }
  } else {
    LOG_INFO("Removed lob file: %s", lob_file.c_str());
  }

  LOG_INFO("Table destroyed successfully, name=%s", name());
  return RC::SUCCESS;
}

RC Table::insert_record(Record &record) { return engine_->insert_record(record); }

RC Table::insert_chunk(const Chunk &chunk) { return engine_->insert_chunk(chunk); }

RC Table::visit_record(const RID &rid, function<bool(Record &)> visitor) { return engine_->visit_record(rid, visitor); }

RC Table::insert_record_with_trx(Record &record, Trx *trx) { return engine_->insert_record_with_trx(record, trx); }
RC Table::delete_record_with_trx(const Record &record, Trx *trx)
{
  return engine_->delete_record_with_trx(record, trx);
}

RC Table::update_record_with_trx(const Record &old_record, const Record &new_record, Trx *trx)
{
  // 1. 直接调用 engine 的 delete_record (这个在 HeapTableEngine 里已经实现了)
  // 它会负责删除数据和更新索引
  RC rc = engine_->delete_record(old_record);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to delete old record during update. rc=%s", strrc(rc));
    return rc;
  }

  // 2. 直接调用 engine 的 insert_record (这个在 HeapTableEngine 里也实现了)
  // 注意：我们需要一个非 const 的 copy
  Record record_to_insert = new_record;
  rc                      = engine_->insert_record(record_to_insert);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to insert new record during update. rc=%s", strrc(rc));
    return rc;
  }

  return RC::SUCCESS;
}

RC Table::get_record(const RID &rid, Record &record) { return engine_->get_record(rid, record); }

const char *Table::name() const { return table_meta_.name(); }

const TableMeta &Table::table_meta() const { return table_meta_; }

RC Table::make_record(int value_num, const Value *values, Record &record)
{
  RC rc = RC::SUCCESS;
  // 检查字段类型是否一致
  if (value_num + table_meta_.sys_field_num() != table_meta_.field_num()) {
    LOG_WARN("Input values don't match the table's schema, table name:%s", table_meta_.name());
    return RC::SCHEMA_FIELD_MISSING;
  }

  const int normal_field_start_index = table_meta_.sys_field_num();
  // 复制所有字段的值
  int   record_size = table_meta_.record_size();
  char *record_data = (char *)malloc(record_size);
  memset(record_data, 0, record_size);

  for (int i = 0; i < value_num && OB_SUCC(rc); i++) {
    const FieldMeta *field = table_meta_.field(i + normal_field_start_index);
    const Value     &value = values[i];
    // 如果字段是 DATE 类型，而输入是字符串（CHARS），直接尝试转换
    if (field->type() == AttrType::DATES && value.attr_type() == AttrType::CHARS) {
      Value real_value;
      // 这里利用你写好的 DateType().set_value_from_str
      rc = DateType().set_value_from_str(real_value, value.get_string());
      if (OB_FAIL(rc)) {
        LOG_WARN("failed to parse date string '%s' for field '%s'", 
               value.get_string().c_str(), field->name());
        break;
      }
      rc = set_value_to_record(record_data, real_value, field);
    } else if (field->type() != value.attr_type()) {
      Value real_value;
      rc = Value::cast_to(value, field->type(), real_value);
      if (OB_FAIL(rc)) {
        LOG_WARN("failed to cast value. table name:%s,field name:%s,value:%s ",
            table_meta_.name(), field->name(), value.to_string().c_str());
        break;
      }
      rc = set_value_to_record(record_data, real_value, field);
    } else {
      rc = set_value_to_record(record_data, value, field);
    }
  }
  if (OB_FAIL(rc)) {
    LOG_WARN("failed to make record. table name:%s", table_meta_.name());
    free(record_data);
    return rc;
  }

  record.set_data_owner(record_data, record_size);
  return RC::SUCCESS;
}

RC Table::set_value_to_record(char *record_data, const Value &value, const FieldMeta *field)
{
  RC rc = RC::SUCCESS;

  // 根据字段的实际类型（FieldMeta）进行分类处理
  switch (field->type()) {
    case AttrType::DATES: {
      // 如果 SQL 中传入的是字符串（例如 '2026-01-05'），则尝试解析
      if (value.attr_type() == AttrType::CHARS) {
        Value date_value;
        // 调用 DateType 提供的字符串转日期功能
        rc = DateType().set_value_from_str(date_value, value.get_string());
        if (rc != RC::SUCCESS) {
          LOG_WARN("failed to parse date from string: %s", value.get_string().c_str());
          return RC::SCHEMA_FIELD_TYPE_MISMATCH;
        }

        // 将转换后的日期数值写入 record_data
        memcpy(record_data + field->offset(), date_value.data(), field->len());
      }
      // 如果输入本身就是 DATES 类型，则直接拷贝
      else if (value.attr_type() == AttrType::DATES) {
        memcpy(record_data + field->offset(), value.data(), field->len());
      } else {
        LOG_WARN("type mismatch for date field. input type=%d", (int)value.attr_type());
        return RC::SCHEMA_FIELD_TYPE_MISMATCH;
      }
    } break;

    case AttrType::CHARS: {
      // 针对字符串类型的特殊逻辑：处理截断和 \0 终止符
      size_t       copy_len = field->len();
      const size_t data_len = value.length();
      if (copy_len > data_len) {
        copy_len = data_len + 1;
      }
      memcpy(record_data + field->offset(), value.data(), copy_len);
    } break;

    default: {
      // 对于 INT, FLOAT 等其他类型，直接按长度进行物理拷贝
      // 注意：这里需要确保 value.length() 与 field->len() 一致，或已完成 Cast 转换
      memcpy(record_data + field->offset(), value.data(), field->len());
    } break;
  }

  return RC::SUCCESS;
}

RC Table::get_record_scanner(RecordScanner *&scanner, Trx *trx, ReadWriteMode mode)
{
  return engine_->get_record_scanner(scanner, trx, mode);
}

RC Table::get_chunk_scanner(ChunkFileScanner &scanner, Trx *trx, ReadWriteMode mode)
{
  return engine_->get_chunk_scanner(scanner, trx, mode);
}

RC Table::create_index(Trx *trx, const FieldMeta *field_meta, const char *index_name, bool is_unique)
{
  return engine_->create_index(trx, field_meta, index_name, is_unique);  // 传递参数
}

RC Table::delete_record(const Record &record) { return engine_->delete_record(record); }

Index *Table::find_index(const char *index_name) const { return engine_->find_index(index_name); }
Index *Table::find_index_by_field(const char *field_name) const { return engine_->find_index_by_field(field_name); }

RC Table::sync() { return engine_->sync(); }
