use super::{Archives, Available, Progress, Provider};
use crate::url_policy;
use crate::Unreachable;
use std::path::Path;

#[derive(Debug, Default)]
pub struct Rokori;

// Rokori ships one engine version at a time, so a new engine means a new Cordial build
fn version() -> Available {
    Available { name: "2.742.0.1059".into(), code: 1059 }
}

impl Provider for Rokori {
    fn name(&self) -> &'static str {
        "rokori"
    }

    fn needs_network(&self) -> bool {
        true
    }

    fn newest(&self, progress: &mut dyn FnMut(Progress)) -> Result<Available, Unreachable> {
        progress(Progress::Asking { provider: self.name() });
        Ok(version())
    }

    fn fetch(
        &self,
        wanted: &Available,
        cancel: &super::Cancel,
        into: &Path,
        progress: &mut dyn FnMut(Progress),
    ) -> Result<Archives, Unreachable> {
        if into.read_dir().map(|mut d| d.next().is_some()).unwrap_or(false) {
            return Err(Unreachable::NoSource { why: format!("{} is not empty", into.display()) });
        }
        if wanted.name != version().name {
            return Err(Unreachable::NoSource { why: format!("Rokori has {}, not {}", version().name, wanted.name) });
        }
        let archive = "https://setup.rokori.com/Rokori.apk";
        let dest = into.join("base.apk");
        super::mirror::download(&url_policy::Allowed::exactly("setup.rokori.com"), archive, cancel, &dest, progress)?;
        super::mirror::classify(std::slice::from_ref(&dest)).ok_or_else(|| {
            let _ = std::fs::remove_file(&dest);
            Unreachable::Malformed {
                url: archive.into(),
                why: format!("{} is missing from the archive", crate::apk::LIBRARY_IN_APK),
            }
        })
    }
}
