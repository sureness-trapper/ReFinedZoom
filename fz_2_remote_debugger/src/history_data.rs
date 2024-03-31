use std::collections::VecDeque;
use std::time::Duration;
use fz_2_common::messages::TimeStamp;

const HISTORY_DURATION: Duration = Duration::from_secs(10);

pub struct HistoryData<T> {
    history: VecDeque<(TimeStamp, T)>,
}

impl<T> Default for HistoryData<T> {
    fn default() -> Self {
        Self {
            history: VecDeque::new(),
        }
    }
}

impl<T> HistoryData<T> {
    pub fn push(&mut self, time_stamp: TimeStamp, data: T) {
        // Check if this time stamp is the newer than the first,
        // meaning most likely the time stamps have reset, probably due to
        // relaunching the server.
        // In which case clear the history.
        if let Some((t, _)) = self.history.front() {
            if t.is_after(&time_stamp) {
                self.history.clear();
            }
        }

        // Check if this time stamp is the newer than the last
        if let Some((t, _)) = self.history.back() {
            if t.is_after(&time_stamp) {
                // data is older, so ignore
                return;
            }
        }

        // Remove data more than HISTORY_DURATION older than time_stamp
        while let Some((t, _)) = self.history.front() {
            if time_stamp.duration_since(t) > HISTORY_DURATION {
                self.history.pop_front();
            } else {
                break;
            }
        }

        self.history.push_back((time_stamp, data));
    }

    pub fn latest(&self) -> Option<&T> {
        self.history.back().map(|(_, d)| d)
    }

    pub fn iter(&self) -> impl Iterator<Item=(f64, &T)> {
        self.history.front().zip(self.history.back()).into_iter().flat_map(|((t0, _), (t1, _))| {
            let duration = t1.duration_since(t0).as_secs_f64();

            self.history.iter().map(move |(t, d)| {
                let x = (t.duration_since(t0).as_secs_f64() / duration).clamp(0.0, 1.0);
                (x, d)
            })
        })
    }
}
