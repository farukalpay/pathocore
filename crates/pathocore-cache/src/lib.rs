use serde::{Deserialize, Serialize};
use std::collections::{HashMap, VecDeque};
use std::hash::Hash;

#[derive(Debug, Clone, Copy, Serialize, Deserialize, Default, PartialEq, Eq)]
pub struct CacheStats {
    pub entries: usize,
    pub bytes: usize,
    pub hits: u64,
    pub misses: u64,
    pub evictions: u64,
}

#[derive(Debug, Clone)]
pub struct LruByteCache<K, V> {
    budget: usize,
    bytes: usize,
    order: VecDeque<K>,
    entries: HashMap<K, (V, usize)>,
    hits: u64,
    misses: u64,
    evictions: u64,
}

impl<K, V> LruByteCache<K, V>
where
    K: Clone + Eq + Hash,
    V: Clone,
{
    pub fn new(budget: usize) -> Self {
        Self {
            budget,
            bytes: 0,
            order: VecDeque::new(),
            entries: HashMap::new(),
            hits: 0,
            misses: 0,
            evictions: 0,
        }
    }

    pub fn get(&mut self, key: &K) -> Option<V> {
        if let Some((value, _)) = self.entries.get(key) {
            self.hits += 1;
            let value = value.clone();
            self.touch(key);
            Some(value)
        } else {
            self.misses += 1;
            None
        }
    }

    pub fn put(&mut self, key: K, value: V, bytes: usize) {
        if let Some((_, old_bytes)) = self.entries.remove(&key) {
            self.bytes = self.bytes.saturating_sub(old_bytes);
            self.order.retain(|candidate| candidate != &key);
        }
        self.bytes = self.bytes.saturating_add(bytes);
        self.entries.insert(key.clone(), (value, bytes));
        self.order.push_front(key);
        self.trim();
    }

    pub fn stats(&self) -> CacheStats {
        CacheStats {
            entries: self.entries.len(),
            bytes: self.bytes,
            hits: self.hits,
            misses: self.misses,
            evictions: self.evictions,
        }
    }

    fn touch(&mut self, key: &K) {
        self.order.retain(|candidate| candidate != key);
        self.order.push_front(key.clone());
    }

    fn trim(&mut self) {
        while self.budget > 0 && self.bytes > self.budget {
            let Some(key) = self.order.pop_back() else {
                break;
            };
            if let Some((_, bytes)) = self.entries.remove(&key) {
                self.bytes = self.bytes.saturating_sub(bytes);
                self.evictions += 1;
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn evicts_least_recent_entry() {
        let mut cache = LruByteCache::new(12);
        cache.put("a", 1, 6);
        cache.put("b", 2, 4);
        assert_eq!(cache.get(&"a"), Some(1));
        cache.put("c", 3, 6);
        assert_eq!(cache.get(&"b"), None);
        assert_eq!(cache.stats().evictions, 1);
    }
}
